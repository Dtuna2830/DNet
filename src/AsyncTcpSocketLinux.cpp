#include "DNet/AsyncTcpSocket.h"

namespace DNet
{

Error AsyncTcpSocket::open(AddressType addrType)
{
	int af = Address::AddressFamily(addrType);

	socketHandle = socket(af, SOCK_STREAM, IPPROTO_TCP);
	if (socketHandle < 0) return Error(errno);
	return Error();
}

Error AsyncTcpSocket::bind(const Endpoint &endpoint)
{
	int bindResult = ::bind(socketHandle, endpoint.get(), endpoint.length());
	if (bindResult < 0) return Error(errno);
	return Error();
}

Error AsyncTcpSocket::listen(int backlog)
{
	int listenResult = ::listen(socketHandle, backlog);
	if (listenResult < 0) return Error(errno);
	return Error();
}

Error AsyncTcpSocket::close()
{
	// closing an fd does not cancel io_uring requests on it (io_uring holds its own file reference),
	// so cancel pending operations explicitly first. They then complete with -ECANCELED.
	if (socketHandle != InvalidSocket)
	{
		io_uring *ring = eventLoop.getEventHandle();
		io_uring_sqe *sqe = io_uring_get_sqe(ring);
		if (!sqe)
		{
			io_uring_submit(ring);
			sqe = io_uring_get_sqe(ring);
		}
		if (sqe)
		{
			io_uring_prep_cancel_fd(sqe, socketHandle, IORING_ASYNC_CANCEL_ALL);
			io_uring_sqe_set_data(sqe, nullptr); // ignored by run()
			io_uring_submit(ring);
		}
	}

	int closeResult = ::close(socketHandle);
	socketHandle = InvalidSocket;
	if (closeResult < 0) return Error(errno);
	return Error();
}

Error AsyncTcpSocket::shutdown(ShutdownType type)
{
	int how;
	if (type == ShutdownType::Recv) how = SHUT_RD;
	else if (type == ShutdownType::Send) how = SHUT_WR;
	else if (type == ShutdownType::Both) how = SHUT_RDWR;
	else return Error(ErrorCode::InvalidArgument);

	int shutdownResult = ::shutdown(socketHandle, how);
	if (shutdownResult < 0) return Error(errno);
	return Error();
}

Error AsyncTcpSocket::asyncConnect(const Endpoint &endpoint, ConnectCallback callback)
{
	EventPool *pool = &eventLoop.getEventPool();
	Event *event = pool->allocateEvent(EventType::Connect);
	memcpy(&event->addr, endpoint.get(), endpoint.length());
	event->eventCallback = [pool, callback](int32_t, Event *ev)
	{
		Error err(ev->error);
		callback(err);
		pool->deallocateEvent(ev);
	};

	io_uring_sqe *sqe = io_uring_get_sqe(eventLoop.getEventHandle());
	if (!sqe)
	{
		pool->deallocateEvent(event);
		return Error(EBUSY);
	}

	io_uring_prep_connect(sqe, socketHandle, reinterpret_cast<sockaddr *>(&event->addr), endpoint.length());
	io_uring_sqe_set_data(sqe, event);

	int result = io_uring_submit(eventLoop.getEventHandle());
	if (result < 0)
	{
		pool->deallocateEvent(event);
		return Error(-result);
	}
	return Error();
}

Error AsyncTcpSocket::asyncAccept(AcceptCallback callback)
{
	EventLoop *loop = &eventLoop;
	EventPool *pool = &loop->getEventPool();
	Event *event = pool->allocateEvent(EventType::Accept);
	event->addrLen = sizeof(sockaddr_storage);
	event->eventCallback = [loop, pool, callback](int32_t fd, Event *ev)
	{
		Error err(ev->error);
		Endpoint remoteEndpoint;
		if (err.ok())
		{
			remoteEndpoint = Endpoint(reinterpret_cast<sockaddr *>(&ev->addr));
			callback(err, AsyncTcpSocket(*loop, fd), remoteEndpoint);
		}
		else
		{
			callback(err, AsyncTcpSocket(*loop), remoteEndpoint);
		}
		pool->deallocateEvent(ev);
	};

	io_uring_sqe *sqe = io_uring_get_sqe(eventLoop.getEventHandle());
	if (!sqe)
	{
		pool->deallocateEvent(event);
		return Error(EBUSY);
	}

	io_uring_prep_accept(sqe, socketHandle, reinterpret_cast<sockaddr *>(&event->addr),
						 reinterpret_cast<socklen_t *>(&event->addrLen), 0);
	io_uring_sqe_set_data(sqe, event);

	int result = io_uring_submit(eventLoop.getEventHandle());
	if (result < 0)
	{
		pool->deallocateEvent(event);
		return Error(-result);
	}
	return Error();
}

Error AsyncTcpSocket::asyncRecv(size_t size, RecvCallback callback)
{
	EventPool *pool = &eventLoop.getEventPool();
	Event *event = pool->allocateEvent(EventType::Read);
	event->buffer.reserve(size);
	event->eventCallback = [pool, callback](int32_t bytesReceived, Event *ev)
	{
		Error err(ev->error);
		callback(err, ev->buffer.data(), bytesReceived);
		pool->deallocateEvent(ev);
	};

	io_uring_sqe *sqe = io_uring_get_sqe(eventLoop.getEventHandle());
	if (!sqe)
	{
		pool->deallocateEvent(event);
		return Error(EBUSY);
	}

	io_uring_prep_recv(sqe, socketHandle, event->buffer.data(), event->buffer.capacity(), 0);
	io_uring_sqe_set_data(sqe, event);

	int result = io_uring_submit(eventLoop.getEventHandle());
	if (result < 0)
	{
		pool->deallocateEvent(event);
		return Error(-result);
	}
	return Error();
}

Error AsyncTcpSocket::asyncSend(const char *data, size_t size, SendCallback callback)
{
	EventPool *pool = &eventLoop.getEventPool();
	Event *event = pool->allocateEvent(EventType::Write);
	event->buffer.assign(data, size);
	event->eventCallback = [pool, callback](int32_t bytesSent, Event *ev)
	{
		Error err(ev->error);
		callback(err, bytesSent);
		pool->deallocateEvent(ev);
	};

	io_uring_sqe *sqe = io_uring_get_sqe(eventLoop.getEventHandle());
	if (!sqe)
	{
		pool->deallocateEvent(event);
		return Error(EBUSY);
	}

	io_uring_prep_send(sqe, socketHandle, event->buffer.data(), event->buffer.size(), 0);
	io_uring_sqe_set_data(sqe, event);

	int result = io_uring_submit(eventLoop.getEventHandle());
	if (result < 0)
	{
		pool->deallocateEvent(event);
		return Error(-result);
	}
	return Error();
}

Error AsyncTcpSocket::asyncRecvZc(char *data, size_t size, RecvCallback callback)
{
	EventPool *pool = &eventLoop.getEventPool();
	Event *event = pool->allocateEvent(EventType::Read);
	event->eventCallback = [pool, callback, data](int32_t bytesReceived, Event *ev)
	{
		Error err(ev->error);
		callback(err, data, bytesReceived);
		pool->deallocateEvent(ev);
	};

	io_uring_sqe *sqe = io_uring_get_sqe(eventLoop.getEventHandle());
	if (!sqe)
	{
		pool->deallocateEvent(event);
		return Error(EBUSY);
	}

	io_uring_prep_recv(sqe, socketHandle, data, size, 0);
	io_uring_sqe_set_data(sqe, event);

	int result = io_uring_submit(eventLoop.getEventHandle());
	if (result < 0)
	{
		pool->deallocateEvent(event);
		return Error(-result);
	}
	return Error();
}

Error AsyncTcpSocket::asyncSendZc(const char *data, size_t size, SendCallback callback)
{
	EventPool *pool = &eventLoop.getEventPool();
	Event *event = pool->allocateEvent(EventType::Write);
	event->eventCallback = [pool, callback](int32_t bytesSent, Event *ev)
	{
		Error err(ev->error);
		callback(err, bytesSent);
		pool->deallocateEvent(ev);
	};

	io_uring_sqe *sqe = io_uring_get_sqe(eventLoop.getEventHandle());
	if (!sqe)
	{
		pool->deallocateEvent(event);
		return Error(EBUSY);
	}

	io_uring_prep_send(sqe, socketHandle, data, size, 0);
	io_uring_sqe_set_data(sqe, event);

	int result = io_uring_submit(eventLoop.getEventHandle());
	if (result < 0)
	{
		pool->deallocateEvent(event);
		return Error(-result);
	}
	return Error();
}

} // namespace DNet
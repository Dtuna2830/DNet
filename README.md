<img src="assets/header.png" alt="DNet logo" width="420" />

Completion-based C++20 networking library for Windows and Linux.

## Features

- Asynchronous, completion-based API built around an event loop
- Unified TCP and UDP support via `AsyncTcpSocket` and `AsyncUdpSocket`
- Native backends for Windows (IOCP) and Linux (io_uring)
- IPv4/IPv6 support
- Explicit error reporting

## Installation

### Requirements

- C++20 compiler
- CMake 3.14+
- Linux only: kernel 5.19+ and liburing 2.2+

### CMake

With `FetchContent`:

```cmake
include(FetchContent)
FetchContent_Declare(
    DNet
    GIT_REPOSITORY https://github.com/Dtuna2830/DNet.git
    GIT_TAG main
)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(DNet)

target_link_libraries(target PRIVATE DNet)
```

With `add_subdirectory`:

```cmake
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(external/DNet)
target_link_libraries(target PRIVATE DNet)
```

## Usage

```cpp
#include <DNet/AsyncUdpSocket.h>
#include <iostream>
#include <string>

using namespace DNet;

int main()
{
	EventLoop loop;
	AsyncUdpSocket socket(loop);
	Endpoint endpoint = Endpoint::LoopbackV4(1234);
	std::string message = "Hello DNet!";

	socket.open(endpoint.address().type());
	socket.bind(endpoint);

	socket.asyncRecv([](const Error &err, const char *data, size_t size, const Endpoint &remote)
	{
		if (err.ok())
		{
			std::cout << "Received: " << std::string(data, size) << std::endl;
		}
	});

	socket.asyncSend(message.data(), message.size(), endpoint, [](const Error &err, size_t sent)
	{
		if (err.ok())
		{
			std::cout << "Sent " << sent << " bytes" << std::endl;
		}
	});

	loop.run();
}
```

See [examples](examples) and the [API reference](https://dtuna2830.github.io/DNet/) for more.

## License

DNet is distributed under the terms described in [LICENSE](LICENSE).
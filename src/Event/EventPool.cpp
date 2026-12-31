#include "DNet/Event/EventPool.h"

namespace DNet
{

EventPool::EventPool(size_t initialSize) : initSize(initialSize)
{
	events.reserve(initialSize);
	for (size_t i = 0; i < initialSize; ++i)
	{
		events.push_back(new Event(EventType::Read));
	}
}

EventPool::~EventPool()
{
	for (Event *event : events)
	{
		delete event;
	}
	events.clear();
}

Event *EventPool::allocateEvent(EventType type)
{
	Event *event = nullptr;
	if (!events.empty())
	{
		event = events.back();
		events.pop_back();
	}
	else
	{
		event = new Event(type);
	}
	event->reset(type);
	return event;
}

void EventPool::deallocateEvent(Event *event)
{
	// Note: You should call this function at the end of the callback, as it destroys the callback.
	event->eventCallback = nullptr;
	if (events.size() < initSize)
	{
		events.push_back(event);
	}
	else
	{
		delete event;
	}
}

} // namespace DNet

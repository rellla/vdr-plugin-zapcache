// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>

// A single bounded request, dispatched only by the VDR main thread.
// Never store a caller-owned pointer or hold the queue lock during detach.
// A request that expires before dispatch is removed; an in-flight release
// can finish after a timeout, but only affects speculative cache receivers.
class cZapYieldQueue {
	using Clock = std::chrono::steady_clock;
	struct State {
		int device;
		Clock::time_point deadline;
		bool running = false;
		bool done = false;
		bool released = false;
	};
	std::mutex mutex;
	std::condition_variable changed;
	std::shared_ptr<State> pending;
	bool stopped = false;
public:
	bool Request(int device, std::chrono::milliseconds timeout = std::chrono::milliseconds(500))
	{
		std::unique_lock<std::mutex> lock(mutex);
		if (stopped || pending || device < 0 || timeout.count() <= 0)
			return false;
		auto state = std::make_shared<State>(State{device, Clock::now() + timeout});
		pending = state;
		if (!changed.wait_until(lock, state->deadline, [&] { return stopped || state->done; })) {
			if (pending == state && !state->running)
				pending.reset();
			return false;
		}
		return !stopped && state->released;
	}

	template<class Release>
	void Dispatch(Release release)
	{
		std::shared_ptr<State> state;
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (stopped || !pending || pending->running)
				return;
			if (Clock::now() >= pending->deadline) {
				pending.reset();
				return;
			}
			state = pending;
			state->running = true;
		}
		bool released = release(state->device);
		{
			std::lock_guard<std::mutex> lock(mutex);
			state->released = released;
			state->done = true;
			if (pending == state)
				pending.reset();
		}
		changed.notify_all();
	}

	void Stop()
	{
		{
			std::lock_guard<std::mutex> lock(mutex);
			stopped = true;
			pending.reset();
		}
		changed.notify_all();
	}
};

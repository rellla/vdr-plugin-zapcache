// SPDX-License-Identifier: AGPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>
#include <future>
#include <thread>
#include "../zapcache_yield_queue.h"

using namespace std::chrono_literals;

TEST_CASE("Speculative handoff is bounded and owned by dispatch")
{
	cZapYieldQueue queue;
	REQUIRE_FALSE(queue.Request(-1));
	REQUIRE_FALSE(queue.Request(2, 1ms));
	int calls = 0;
	queue.Dispatch([&](int) { ++calls; return true; });
	REQUIRE(calls == 0);

	auto request = std::async(std::launch::async, [&] { return queue.Request(2, 2s); });
	auto deadline = std::chrono::steady_clock::now() + 2s;
	int device = -1;
	while (!calls && std::chrono::steady_clock::now() < deadline) {
		queue.Dispatch([&](int index) {
			device = index;
			++calls;
			return true;
		});
		if (!calls) std::this_thread::sleep_for(1ms);
	}
	REQUIRE(request.get());
	REQUIRE(device == 2);
	REQUIRE(calls == 1);
	queue.Dispatch([&](int) { ++calls; return true; });
	REQUIRE(calls == 1);

	auto rejected = std::async(std::launch::async, [&] { return queue.Request(3, 2s); });
	deadline = std::chrono::steady_clock::now() + 2s;
	while (calls == 1 && std::chrono::steady_clock::now() < deadline) {
		queue.Dispatch([&](int) { ++calls; return false; });
		if (calls == 1) std::this_thread::sleep_for(1ms);
	}
	REQUIRE_FALSE(rejected.get());
	REQUIRE(calls == 2);

	queue.Stop();
	REQUIRE_FALSE(queue.Request(2));
	queue.Dispatch([&](int) { ++calls; return true; });
	REQUIRE(calls == 2);
}

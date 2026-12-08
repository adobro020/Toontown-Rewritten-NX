// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: C++ exceptions and std::thread, with
// the x86-64 libstdc++ and libgcc_s Box64 emulates (its bundled copies, in
// /usr/lib/box64-x86_64-linux-gnu): the unwinder reads the program's
// .eh_frame and walks emulated frames. Exceptions thrown through several
// frames, caught by base class, rethrown, thrown in a thread and carried
// back with std::exception_ptr; std::thread, std::mutex, std::async,
// destructors run during unwinding.
#include <atomic>
#include <cstdio>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

static int failed;
#define CHECK(c, ...) do { if (!(c)) { failed++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
	std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::atomic<int> destroyed{0};
struct Guard { ~Guard() { destroyed++; } };

struct GameError : std::runtime_error {
	int code;
	GameError(const std::string &w, int c) : std::runtime_error(w), code(c) {}
};

static int deep(int n)
{
	Guard g;
	std::vector<std::string> junk(3, "frame");
	if (n == 0)
		throw GameError("bottom of the stack", 1234);
	return deep(n - 1) + 1;
}

int main()
{
	try {
		deep(20);
		CHECK(false, "no exception");
	} catch (const std::exception &e) {
		auto *ge = dynamic_cast<const GameError *>(&e);
		CHECK(ge && ge->code == 1234 && std::string(e.what()) == "bottom of the stack", "caught by base");
	}
	CHECK(destroyed == 21, "destructors during unwinding: %d", destroyed.load());

	int rethrown = 0;
	try {
		try {
			throw std::out_of_range("first");
		} catch (...) {
			rethrown++;
			throw;
		}
	} catch (const std::out_of_range &e) {
		rethrown += std::string(e.what()) == "first";
	}
	CHECK(rethrown == 2, "rethrow");

	try {
		std::map<int, int> m;
		(void)m.at(7);
	} catch (const std::out_of_range &) {
		rethrown++;
	}
	CHECK(rethrown == 3, "library-thrown out_of_range");

	/* Exceptions in threads, carried back */
	std::exception_ptr ep;
	std::thread t([&] {
		try {
			deep(5);
		} catch (...) {
			ep = std::current_exception();
		}
	});
	t.join();
	try {
		if (ep)
			std::rethrow_exception(ep);
		CHECK(false, "no exception from the thread");
	} catch (const GameError &e) {
		CHECK(e.code == 1234, "exception_ptr across threads");
	}

	/* std::thread and std::mutex */
	std::mutex mu;
	long total = 0;
	std::vector<std::thread> pool;
	for (int i = 0; i < 6; i++)
		pool.emplace_back([&, i] {
			for (int k = 0; k < 10000; k++) {
				std::lock_guard<std::mutex> l(mu);
				total += i;
			}
		});
	for (auto &th : pool)
		th.join();
	CHECK(total == 10000L * (0 + 1 + 2 + 3 + 4 + 5), "std::mutex total %ld", total);

	auto fut = std::async(std::launch::async, [] { return std::string("from async"); });
	CHECK(fut.get() == "from async", "std::async");
	auto bad = std::async(std::launch::async, []() -> int { throw std::logic_error("in a future"); });
	try {
		bad.get();
		CHECK(false, "future did not throw");
	} catch (const std::logic_error &) {
	}
	auto sp = std::make_shared<std::string>("shared");
	std::weak_ptr<std::string> wp = sp;
	sp.reset();
	CHECK(wp.expired(), "shared_ptr freed");

	std::printf("cxx: exceptions through 21 frames, rethrow, across threads; std::thread x6, async\n");
	if (failed) {
		std::printf("%d check(s) failed\n", failed);
		return 1;
	}
	std::printf("PASS\n");
	return 0;
}

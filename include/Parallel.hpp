#pragma once

#include <algorithm>
#include <cstddef>
#include <exception>
#include <thread>
#include <vector>

// Call body(i) for every i in [0, count), split across the hardware threads.
// Every index must be independent of the others. The first exception thrown
// by a worker is rethrown in the calling thread once all workers are done.
template <class Body>
void parallelFor(std::size_t count, Body body) {
	const std::size_t hardware = std::max(1u, std::thread::hardware_concurrency());
	const std::size_t workers = std::min(count, hardware);
	if (workers <= 1) {
		for (std::size_t i = 0; i < count; ++i)
			body(i);
		return;
	}

	std::vector<std::exception_ptr> errors(workers);
	std::vector<std::thread> threads;
	threads.reserve(workers - 1);
	const auto run = [&](std::size_t worker) {
		try {
			for (std::size_t i = worker; i < count; i += workers)
				body(i);
		} catch (...) {
			errors[worker] = std::current_exception();
		}
	};
	for (std::size_t worker = 1; worker < workers; ++worker)
		threads.emplace_back(run, worker);
	run(0);
	for (auto& thread : threads)
		thread.join();
	for (const auto& error : errors)
		if (error)
			std::rethrow_exception(error);
}

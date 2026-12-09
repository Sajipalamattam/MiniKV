#pragma once

#include<vector>
#include<thread>
#include <queue>
#include<functional>
#include <mutex>
#include<condition_variable>

class ThreadPool {
public:
	 explicit ThreadPool(size_t numThreads);
	~ThreadPool();
	void enqueue(std::function<void()> task);


private:
	std::queue<std::function<void()>> tasks_;
	std::mutex cv_mutex_;
	std::condition_variable cv_;
	bool stop_ = false;
	std::vector<std::thread> workers_;

};
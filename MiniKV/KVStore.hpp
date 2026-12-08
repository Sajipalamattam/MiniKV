#pragma once //used to prevent duplicates

#include<string>
#include<unordered_map>
#include<optional>
#include<chrono>
#include<list>
#include<fstream>
#include<shared_mutex>
#include<mutex>
#include<thread>
#include<condition_variable>
 
class KVStore {

public:
	KVStore();
	~KVStore();
	void set(const std::string& key, const std::string& value);
	std::optional<std::string> get(const std::string& key) ;
	bool del(const std::string& key);
	bool save(const std::string& filename) const;
	bool load(const std::string& filenname);
	bool expire(const std::string& key, int seconds);
	std::optional<long long> ttl(const std::string& key);
	void setMaxKey(size_t maxKeys);
	bool enableAOF(const std::string& filename);
	size_t size() const;


private:
	void cleanupLoop();   
	void purgeExpiredKeys();  //to remove unwanted expired keys
	using Timepoint = std::chrono::steady_clock::time_point; //pc steady time from starting

	struct Entry {
		std::string value;
		std::optional<Timepoint> expires_at = std::nullopt;
		std::list<std::string>::iterator lru_it; //to iterate
	};

	std::unordered_map<std::string, Entry> store_;  //before it was just <string,string>, where 2nd string collects the value, now i need to collect value and Expire time, so we created struct entry with value and expire_at
	bool isExpired(const Entry& entry) const;
	std::list<std::string> lru_list_;
	size_t max_keys_ = 0;

	void evictIfNeeded();
	std::ofstream aof_file_;  //to keep log open for faster appends
	bool aof_enabled_ = false;
	bool is_replaying_ = false;
	void appendToAOF(const std::string& commandLine);
	mutable std::shared_mutex mutex_;
	std::mutex cv_mutex_;
	std::condition_variable cv_;
	bool stop_cleanup_ = false;
	std::thread cleanup_thread_;

};


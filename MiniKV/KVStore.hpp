#pragma once //used to prevent duplicates

#include<string>
#include<unordered_map>
#include<optional>
#include<chrono>
#include<list>

class KVStore {

public:
	void set(const std::string& key, const std::string& value);
	std::optional<std::string> get(const std::string& key) ;
	bool del(const std::string& key);
	bool save(const std::string& filename) const;
	bool load(const std::string& filenname);
	bool expire(const std::string& key, int seconds);
	std::optional<long long> ttl(const std::string& key);
	void setMaxKey(size_t maxKeys);


private:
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



};


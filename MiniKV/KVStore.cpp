#include "KVStore.hpp"
#include<fstream>
#include<sstream>


KVStore::KVStore() {
	cleanup_thread_ = std::thread(&KVStore::cleanupLoop, this);
}

KVStore::~KVStore() {
	{
		std::lock_guard<std::mutex> lock(cv_mutex_);
		stop_cleanup_ = true;
	}
	cv_.notify_one();
	if (cleanup_thread_.joinable()) {
		cleanup_thread_.join(); // Wait for it to exit cleanly
	}

}

void KVStore::cleanupLoop() {
	std::unique_lock<std::mutex> lock(cv_mutex_);
	while (!stop_cleanup_) {
		cv_.wait_for(lock, std::chrono::seconds(1), [this] {
			return stop_cleanup_;
			});
		if (!stop_cleanup_) {
			purgeExpiredKeys();
		}
	}
}

void KVStore::purgeExpiredKeys() {
	std::unique_lock<std::shared_mutex> lock(mutex_);
	for (auto it = store_.begin();it != store_.end();) {
		if (isExpired(it->second)) {    //expired
			lru_list_.erase(it->second.lru_it);
			it = store_.erase(it);
		}
		else {   //not expired
			++it;   //leave it alone and move to the next thread
		}
	}
}

size_t KVStore::size() const {
	std::shared_lock<std::shared_mutex> lock(mutex_);
	return store_.size();
}


void KVStore::evictIfNeeded() {   //job is to make sure store_ never stays above max_keys_.
	while (max_keys_ > 0 && store_.size() > max_keys_) {
		const std::string& oldestKey = lru_list_.back();  //takes the last element
		store_.erase(oldestKey); //erase from the list
		lru_list_.pop_back(); //remove the end from this list
	}
}


void KVStore::set(const std::string& key, const std::string& value) {
	std::unique_lock<std::shared_mutex> lock(mutex_);
	auto it = store_.find(key);
	if (it != store_.end()) {   //already exists
		it->second.value = value;
		it->second.expires_at = std::nullopt;
		lru_list_.splice(lru_list_.begin(), lru_list_, it->second.lru_it);
	}
	else {
		lru_list_.push_front(key);
		store_[key] = Entry{ value,std::nullopt, lru_list_.begin() };
		evictIfNeeded();
	}
	appendToAOF("SET " + key + " " + value);
}



void KVStore::setMaxKey(size_t maxKeys) {
	std::unique_lock<std::shared_mutex> lock(mutex_);
	max_keys_ = maxKeys;
	evictIfNeeded();
}


bool KVStore::isExpired(const Entry& entry) const {
	return entry.expires_at.has_value() &&      //check if there is any time
		std::chrono::steady_clock::now() >= *entry.expires_at; //current time is greater or equal to expiry time
}

bool KVStore::expire(const std::string& key, int seconds) {
	std::unique_lock<std::shared_mutex> lock(mutex_);
	auto it = store_.find(key);
	if (it == store_.end()) {
		return false;
	}
	if (isExpired(it->second)) {
		lru_list_.erase(it->second.lru_it);
		store_.erase(it);
		return false;
	}
	if (seconds <= 0) {
		lru_list_.erase(it->second.lru_it);
		store_.erase(it);
		appendToAOF("EXPIRE " + key + " " + std::to_string(seconds));
		return true;
	}
	it->second.expires_at = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
	appendToAOF("EXPIRE " + key + " " + std::to_string(seconds));
	return true;
}


std::optional<long long> KVStore::ttl(const std::string& key) {
	std::unique_lock<std::shared_mutex> lock(mutex_);
	auto it = store_.find(key);
	if (it == store_.end()) {
		return std::nullopt;
	}
	if (isExpired(it->second)) {
		lru_list_.erase(it->second.lru_it);
		store_.erase(it);
		return std::nullopt;
	}
	if (!it->second.expires_at.has_value()) {
		return -1;
	}
	auto remaining = std::chrono::duration_cast<std::chrono::seconds>
		(*it->second.expires_at - std::chrono::steady_clock::now()).count();//get time in nanoseconds and convert it into seconds
	return remaining;

}

std::optional<std::string> KVStore::get(const std::string& key) {
	std::unique_lock<std::shared_mutex> lock(mutex_);
	auto it = store_.find(key);
	if (it != store_.end()) {
		if (isExpired(it->second)) {
			lru_list_.erase(it->second.lru_it);
			store_.erase(it);
			return std::nullopt;
		}
		lru_list_.splice(lru_list_.begin(), lru_list_, it->second.lru_it);
		return it->second.value;  //second is Entry and second.value=Entry.value=value
	}
	return std::nullopt;
}

bool KVStore::del(const std::string& key) {
	std::unique_lock<std::shared_mutex> lock(mutex_);
	auto it = store_.find(key);
	if (it != store_.end()) {
		lru_list_.erase(it->second.lru_it);
		store_.erase(it);
		appendToAOF("DEL " + key);
		return true;
	}
	return false;
}

bool KVStore::save(const std::string& filename) const {
	std::shared_lock<std::shared_mutex> lock(mutex_);
	std::ofstream out(filename);
	if (!out) {
		return false;
	}
	// Unpack each key-value pair by const reference (no copying) and write one entry per line
	for (const auto& [key, entry] : store_) {
		if (isExpired(entry)) {
			continue;
		}
		out << key << ' ' << entry.value << '\n';
	}
	return true;
}

bool KVStore::load(const std::string& filename) {
	std::unique_lock<std::shared_mutex> lock(mutex_);
	std::ifstream in(filename);
	if (!in) {
		return false;
	}
	store_.clear(); //to avoid old memory mix up with loading file
	lru_list_.clear();

	std::string line;

	while (std::getline(in, line)) { //in: which is read, line: where to write
		std::istringstream iss(line);
		std::string key, value;
		if (iss >> key && std::getline(iss >> std::ws, value)) {
			auto it = store_.find(key);
			if (it != store_.end()) {
				it->second.value = value;
				it->second.expires_at = std::nullopt;
				lru_list_.splice(lru_list_.begin(), lru_list_, it->second.lru_it);
			}
			else {
				lru_list_.push_front(key);
				store_[key] = Entry{ value, std::nullopt, lru_list_.begin() };
				evictIfNeeded();
			}
		}
	}
	return true;
}

void KVStore::appendToAOF(const std::string& commandLine) {
	if (!(aof_enabled_) || is_replaying_) {
		return;
	}
	aof_file_ << commandLine << '\n';
	aof_file_.flush();
}

bool KVStore::enableAOF(const std::string& filename) {
	std::ifstream in(filename);
	if (in.is_open()) {
		is_replaying_ = true;

		std::string line;
		while (std::getline(in, line)) {
			std::istringstream iss(line);
			std::string cmd;
			iss >> cmd;

			if (cmd == "SET") {
				std::string key, value;
				if (iss >> key && std::getline(iss >> std::ws, value)) {
					set(key, value);
				}
			}
			else if (cmd == "DEL") {
				std::string key;
				if (iss >> key) {
					del(key);
				}
			}
			else if (cmd == "EXPIRE") {
				std::string key;
				int seconds;
				if (iss >> key >> seconds) {
					expire(key, seconds);
				}
			}
		}
		is_replaying_ = false;
		in.close();
	}

	aof_file_.open(filename, std::ios::app); //open the file, if not exist create new or append in back of existing file
	aof_enabled_ = aof_file_.is_open();
	return aof_enabled_;

}



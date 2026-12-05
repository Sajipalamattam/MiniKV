#include "KVStore.hpp"
#include<fstream>
#include<sstream>


void KVStore::set(const std::string& key, const std::string& value) {
	store_[key] = value;
}

std::optional<std::string> KVStore::get(const std::string& key) const {
	auto it = store_.find(key);
	if (it != store_.end()) {
		return it->second;
	}
	return std::nullopt;
}

bool KVStore::del(const std::string& key) {
	return store_.erase(key) > 0; //if founded is more than zero erase it and return true
}

bool KVStore::save(const std::string& filename) const {
	std::ofstream out(filename);
	if (!out) {
		return false;
	}
	// Unpack each key-value pair by const reference (no copying) and write one entry per line
	for (const auto& [key, value] : store_) {
		out << key << ' ' << value << '\n';
	}
	return true;
}

bool KVStore::load(const std::string& filename) {
	std::ifstream in(filename);
	if (!in) {
		return false;
	}
	store_.clear(); //to avoid old memory mix up with loading file
	std::string line;
	while (std::getline(in, line)) { //in: which is read, line: where to write
		std::istringstream iss(line);  
		std::string key, value;
		if (iss >> key && std::getline(iss >> std::ws, value)) {
			store_[key] = value;
		}
	}
	return true;
}
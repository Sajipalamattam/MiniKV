#include "KVStore.hpp"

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

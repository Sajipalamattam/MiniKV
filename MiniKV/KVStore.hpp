#pragma once //used to prevent duplicates

#include<string>
#include<unordered_map>
#include<optional>

class KVStore {

public:
	void set(const std::string& key, const std::string& value);
	std::optional<std::string> get(const std::string& key) const;
	bool del(const std::string& key);
	bool save(const std::string& filename) const;
	bool load(const std::string& filenname);

private:
	std::unordered_map<std::string, std::string> store_;
	
};


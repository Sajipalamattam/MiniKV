#include <iostream>
#include<string>
#include "KVStore.hpp"
#include<sstream>

int main()
{
	std::string sentence;
	KVStore db;
	while (true) {
		std::cout << "kv> ";
		if (!std::getline(std::cin, sentence)) {
			break;
		}
		std::istringstream iss(sentence);
		std::string command;
		if (!(iss >> command)) {
			continue; // Skip empty lines
		}

		if (command == "EXIT") {

			std::cout << "Exiting..." << "\n";
			break;
		}
		else if (command == "SET") {
			std::string key, value;
			if (!(iss >> key >> value)) {
				std::cout << "Usage: SET <key> <value> \n";
			}
			else {
				db.set(key, value);
				std::cout << "OK\n";
			}
		}
		else if (command == "GET") {
			std::string key;
			if (!(iss >> key)) {
				std::cout << "Usage GET <key> \n";
			}
			else {
				auto result = db.get(key);
				if (result.has_value()) {
					std::cout << *result<<"\n"; //dereference the result
				}
				else {
					std::cout << "NIL\n";
				}
			}

		}
		else if (command == "DEL") {
			std::string key;
			if (!(iss >> key)) {
				std::cout << "Usage: DEL <key>\n";
			}
			else {
				if (db.del(key) ){
					std::cout << "OK\n";
				}
				else {
					std::cout << "nil\n";
				}
			}

		}
		else {
			std::cout << "Unknown command\n";
		}
	}

}


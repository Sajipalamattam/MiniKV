#include <iostream>
#include<string>
#include<unordered_map>
#include<sstream>

int main()
{
	std::string sentence;
	std::unordered_map<std::string, std::string> kv_store;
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
				kv_store[key] = value;
				std::cout << "OK\n";
			}
		}
		else if (command == "GET") {
			std::string key;
			if (!(iss >> key)) {
				std::cout << "Usage GET <key> \n";
			}
			else {
				auto it = kv_store.find(key);
				if (it != kv_store.end()) {
					std::cout << it->second << "\n";
				}
				else {
					std::cout << "nil \n";
				}
			}

		}
		else if (command == "DEL") {
			std::string key;
			if (!(iss >> key)) {
				std::cout << "Usage: DEL <key>\n";
			}
			else {
				if (kv_store.erase(key)) {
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


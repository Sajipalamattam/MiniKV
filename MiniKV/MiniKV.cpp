#include "TCPServer.hpp"
#include "ThreadPool.hpp"
#include "KVStore.hpp"

#include <iostream>
#include <string>
#include<sstream>
#include<fstream>


int main(int argc, char* argv[]) 
{
	std::string sentence;
	KVStore db;
	db.enableAOF("minikv.aof");
	// Check if the user launched MiniKV with "--server"
	if (argc > 1 && std::string(argv[1]) == "--server") {
		int port = 6379;
		if (argc > 2) {
			port = std::stoi(argv[2]); // stoi:string to integer, Optional custom port, e.g.: MiniKV.exe --server 8080
		}

		ThreadPool pool(4);
		TCPServer server(db, pool, port);
		server.start(); // Blocks inside the accept() loop until you stop the server
		return 0;
	}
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
			if (!(iss >> key) || !std::getline(iss >> std::ws, value)) {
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
					std::cout << *result << "\n"; //dereference the result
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
				if (db.del(key)) {
					std::cout << "OK\n";
				}
				else {
					std::cout << "nil\n";
				}
			}
		}

		else if (command == "SAVE") {
			std::string filename;
			if (!(iss >> filename)) {
				std::cout << "Usage: SAVE <filename>\n";
			}
			else if (db.save(filename)) {
				std::cout << "OK\n";
			}
			else {
				std::cout << "Error: could not save file\n";
			}
		}

		else if (command == "LOAD") {
			std::string filename;
			if (!(iss >> filename)) {
				std::cout << "Usage: LOAD <filename>\n";
			}
			else if (db.load(filename)) {
				std::cout << "OK\n";
			}
			else {
				std::cout << "Error: could not load file\n";
			}
		}

		else if (command == "EXPIRE") {
			std::string key;
			int seconds;
			if (!(iss >> key >> seconds)) {
				std::cout << "Usage: EXPIRE <key> <seconds>\n";
			}
			if (db.expire(key, seconds)) {
				std::cout << "OK\n";
			}
			else {
				std::cout << "NIL\n";
			}
		}

		else if (command == "TTL") {
			std::string key;
			if (!(iss >> key)) {
				std::cout << "Usage: TTL <key>\n";
			}
			auto remaining = db.ttl(key);
			if (remaining.has_value()) {
				std::cout << *remaining << "\n";
			}
			else {
				std::cout << "NIL\n";
			}
		}

		else if (command == "MAXKEYS") {
			size_t limit;
			if (!(iss >> limit)) {
				std::cout << "Usage: MAXKEYS <limit>\n";
			}
			else {
				db.setMaxKey(limit);
				std::cout << "OK\n";
			}
		}

		else if (command == "SIZE") {
			std::cout << db.size() << "\n";
		}


		else {
			std::cout << "Unknown command\n";
		}

	}

}


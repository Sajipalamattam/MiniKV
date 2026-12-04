#include <iostream>
#include<string>

int main()
{
	std::string sentence;

	while (true) {
		std::cout << "kv> ";
		if (!std::getline(std::cin, sentence)) {
			break;
		}
		if (sentence == "Exit") {

			std::cout << "Exiting..." << "\n";
			break;
		}
		std::cout << "You typed: " << sentence << "\n";
	}

}


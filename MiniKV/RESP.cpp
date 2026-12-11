#include "RESP.hpp"

#include<charconv>
#include<sstream>

namespace RESP {
	namespace {
		//Defensive protocol caps to prevent malicious clients from triggering huge allocations
		constexpr long long MAX_ARGS = 64;
		constexpr long long MAX_BULK_LEN = 64 * 1024 * 1024;// 64 MB max value size
		constexpr size_t MAX_INLINE_LEN = 4096;

		bool parseInt64(std::string_view sv, long long& out) {
			if (sv.empty()) {
				return false;
			}
			const char* begin = sv.data();
			const char* end = sv.data() + sv.size();
			auto [ptr, ec] = std::from_chars(begin, end, out);
			// Must succeed AND consume every character (rejects trailing garbage like "3abc")
			return ec == std::errc() && ptr == end;
		}
	}

	ParseResult ParseCommand(std::string_view buffer) {
		if (buffer.empty()) {
			return { Status::Incomplete };
		}
		// 1. Inline command fallback (e.g., "PING\r\n" from telnet/netcat when first byte is not '*')
		if (buffer[0] != '*') {
			size_t nl_pos = buffer.find('\n');
			if (nl_pos == std::string_view::npos) {
				if (buffer.size() > MAX_INLINE_LEN) {
					return { Status::Error,{}, 0, "ERR Protocol error: inline command too long" };
				}
				return { Status::Incomplete };
			}

			size_t consumed = nl_pos + 1;
			std::string_view line = buffer.substr(0, nl_pos);
			if (!line.empty() && line.back() == '\r') {
				line.remove_suffix(1);
			}

			std::vector<std::string> args;
			std::istringstream iss{ std::string(line) };
			std::string token;
			while (iss >> token) {
				args.push_back(std::move(token));
			}

			return { Status::Complete, std::move(args), consumed, "" };
		}

		// 2. Standard RESP2 Array framing: *<arg_count>\r\n
		size_t header_end = buffer.find("\r\n", 1);//searches buffer for the first occurrence of "\r\n", starting at index 1 (skipping the very first character at index 0), and stores its position in header_end
		if (header_end == std::string_view::npos) {
			if (buffer.size() > 64) {
				return { Status::Error,{}, 0, "ERR Protocol error: invalid multibulk length" };
			}
			return { Status::Incomplete };
		}

		long long arg_count = 0;
		if (!parseInt64(buffer.substr(1, header_end - 1), arg_count)) {
			return { Status::Error,{}, 0, "ERR Protocol error: invalid multibulk length" };
		}

		// Null array (*-1) or empty array (*0) consumes its header and executes nothing
		if (arg_count == -1 || arg_count == 0) {
			return { Status::Complete,{}, header_end + 2, "" };
		}
		if (arg_count < -1 || arg_count > MAX_ARGS) {
			return { Status::Error,{}, 0, "ERR Protocol error: invalid multibulk length" };
		}


	}

	std::string simpleString(std::string_view str) {
		std::string out;
		out.reserve(str.size() + 3); //1 for +, size(), 2 for \r\n
		out.push_back('+'); //+
		out.append(str); //+OK
		out.append("\r\n"); //+OK\r\n
		return out;
	}

	std::string error(std::string_view msg) {
		std::string out;
		out.reserve(msg.size() + 3);
		out.push_back('-');
		out.append(msg);
		out.append("\r\n");
		return out;
	}

	std::string integer(long long value) {
		return ":" + std::to_string(value) + "\r\n";
	}

	std::string bulkString(std::string_view str) {
		std::string header = "$" + std::to_string(str.size()) + "\r\n";
		std::string out;
		out.reserve(header.size() + str.size() + 2);
		out.append(header);
		out.append(str);
		out.append("\r\n");
		return out;
	}

	std::string nullBulkString() {
		return "$-1\r\n";
	}
}
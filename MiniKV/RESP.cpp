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

		// 3.Advance cursor past "*<count>\r\n" and parse each $<len>\r\n<payload>\r\n element
		size_t cursor = header_end + 2;
		std::vector<std::string> args;
		args.reserve(static_cast<size_t>(arg_count));

		for (long long i = 0; i < arg_count; ++i) {
			if (cursor >= buffer.size()) {
				return { Status::Incomplete };
			}

			if (buffer[cursor] != '$') {
				return { Status::Error,{}, 0, "ERR Protocol error: expected '$'" };
			}

			size_t bulk_header_end = buffer.find("\r\n", cursor + 1);
			if (bulk_header_end == std::string_view::npos) {
				if (buffer.size() - cursor > 64) {
					return { Status::Error,{}, 0, "ERR Protocol error: invalid bulk length" };
				}
				return { Status::Incomplete };
			}

			long long bulk_len = 0;
			if (!parseInt64(buffer.substr(cursor + 1, bulk_header_end - (cursor + 1)), bulk_len) ||
				bulk_len < 0 || bulk_len > MAX_BULK_LEN) {
				return { Status::Error,{}, 0, "ERR Protocol error: invalid bulk length" };
			}

			size_t payload_start = bulk_header_end + 2;
			size_t len = static_cast<size_t>(bulk_len);

			// Binary-safe length check: verify all `len` payload bytes PLUS trailing "\r\n" have arrived.
			// Do NOT use find("\r\n") here, because the payload itself may legally contain "\r\n".
			if (buffer.size() - payload_start < len + 2) {
				return { Status::Incomplete };
			}

			// Confirm the exact bytes right after the payload are CRLF
			if (buffer[payload_start + len] != '\r' || buffer[payload_start + len + 1] != '\n') {
				return { Status::Error,{}, 0, "ERR Protocol error: bulk string not terminated by CRLF" };
			}

			args.emplace_back(buffer.substr(payload_start, len));
			cursor = payload_start + len + 2;
		}

		return { Status::Complete, std::move(args), cursor, "" };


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




//1.
//Plain-text shortcut (buffer[0] != '*'): Real Redis clients start every command with *. If the first character is anything else 
// (like someone typing PING\r\n by hand), it searches for \n. If \n has not arrived yet, it returns Incomplete 
// (or Error once the line grows past MAX_INLINE_LEN, 4,096 bytes, so a client cannot send endless text without a newline).
// Once \n arrives, it strips an optional \r, splits words on spaces using std::istringstream, and returns Complete.


//2.
//Read the outer header (*<arg_count>\r\n): It looks for the first \r\n after *. If missing, it returns Incomplete (or Error if more than 64 bytes arrived with no \r\n). 
// Then parseInt64 turns the text between * and \r\n into arg_count:

//0 or -1 (*0\r\n or *-1\r\n) means an empty or null array : consume that header(header_end + 2) and return Complete with no arguments.

//Anything below - 1 or above MAX_ARGS(64) returns Error before args.reserve(...) allocates memory.

//3.
//Loop through each word using cursor: cursor acts as a reading bookmark starting right after* <arg_count>\r\n(header_end + 2).On each iteration i, 
// the code expects one piece shaped like $<len>\r\n<exact bytes>\r\n:
//
//If cursor reaches the end of buffer, the rest of the command has not arrived yet → return Incomplete.
//
//If buffer[cursor] is not '$', the format is broken → return Error.
//
//Find the \r\n ending $<len>, parse bulk_len with parseInt64, and reject negative values or sizes above MAX_BULK_LEN(64 MB).
//
//Jump payload_start past $<len>\r\n(bulk_header_end + 2).
//
//Length check instead of searching : buffer.size() - payload_start < len + 2 checks whether all len data bytes plus the closing \r\n are already in buffer.It avoids find("\r\n") because a value like "hi\r\nthere" legitimately contains \r\n inside those len bytes.
//
//	Verify the two bytes right after len bytes really are '\r' and '\n', append buffer.substr(payload_start, len) to args, and slide cursor forward to payload_start + len + 2.
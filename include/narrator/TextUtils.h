#pragma once

// Shared text cleanup, abbreviation-aware sentence splitting, contraction
// expansion, SDF-font sanitization, and narrative quality validation for
// LlamaNarrator. Single source of truth (replaces duplicated tag/prefix
// stripping between cleanNarrativeText and sanitizeForEngine).

#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace wchess
{
	namespace NarratorText
	{
		inline std::string toLower(std::string_view s)
		{
			std::string out(s);
			std::transform(out.begin(), out.end(), out.begin(),
						   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return out;
		}

		inline std::string trimWhitespace(std::string_view s)
		{
			size_t l = s.find_first_not_of(" \t\r\n");
			if (l == std::string_view::npos)
				return "";
			size_t r = s.find_last_not_of(" \t\r\n");
			return std::string(s.substr(l, r - l + 1));
		}

		inline void replaceAll(std::string& str, std::string_view from, std::string_view to)
		{
			if (from.empty())
				return;
			size_t pos = 0;
			while ((pos = str.find(from, pos)) != std::string::npos)
			{
				str.replace(pos, from.size(), to);
				pos += to.size();
			}
		}

		inline bool isEngineSafeChar(char c)
		{
			if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
				return true;
			if (c == ' ' || c == '\n')
				return true;
			switch (c)
			{
				case '!':
				case '"':
				case '&':
				case '_':
				case '*':
				case '(':
				case ')':
				case '-':
				case '=':
				case '+':
				case '?':
				case '|':
				case '.':
				case ',':
				case ':':
				case ';':
					return true;
				default:
					return false;
			}
		}

		inline const std::vector<std::string>& stopTags()
		{
			// Longer compound tags MUST come before shorter prefixes so stripping
			// never leaves orphan role names ("user", "model", "thought") behind.
			static const std::vector<std::string> tags = {"<|channel>thought\n",
														  "<|channel>thought",
														  "<channel|>",
														  "<|turn>system\n",
														  "<|turn>system",
														  "<|turn>developer\n",
														  "<|turn>developer",
														  "<|turn>user\n",
														  "<|turn>user",
														  "<|turn>model\n",
														  "<|turn>model",
														  "<|turn>",
														  "<turn|>",
														  "<|think|>",
														  "<think>",
														  "</think>",
														  "<start_of_turn>user",
														  "<start_of_turn>model",
														  "<start_of_turn>system",
														  "<start_of_turn>",
														  "</start_of_turn>",
														  "<end_of_turn>",
														  "</end_of_turn>",
														  "<end_of_of_turn>",
														  "</end_of_of_turn>",
														  "<|im_start|>system",
														  "<|im_start|>user",
														  "<|im_start|>assistant",
														  "<|im_start|>",
														  "<|im_end|>",
														  "<|start_header_id|>",
														  "<|end_header_id|>",
														  "<|eot_id|>",
														  "<|eom_id|>",
														  "<|begin_of_text|>",
														  "<|end_of_text|>",
														  "<eos>",
														  "<bos>",
														  "<s>",
														  "</s>",
														  "<turn_end>",
														  "<turn_start>",
														  "[INST]",
														  "[/INST]",
														  "<<SYS>>",
														  "<</SYS>>",
														  "&lt;end_of_turn&gt;",
														  "&lt;start_of_turn&gt;",
														  "&lt;turn|&gt;"};
			return tags;
		}

		// Removes Gemma 4 (<|channel>thought...<channel|>) and Qwen/DeepSeek (<think>...</think>)
		// reasoning blocks, including unclosed trailing thought blocks.
		inline void stripThinkingBlocks(std::string& text)
		{
			const std::pair<std::string_view, std::string_view> pairs[] = {
				{"<|channel>thought", "<channel|>"},
				{"<think>", "</think>"},
			};
			for (const auto& [openTag, closeTag] : pairs)
			{
				while (true)
				{
					size_t openPos = text.find(openTag);
					if (openPos == std::string::npos)
						break;
					size_t closePos = text.find(closeTag, openPos + openTag.size());
					if (closePos == std::string::npos)
					{
						text.erase(openPos);
						break;
					}
					text.erase(openPos, (closePos + closeTag.size()) - openPos);
				}
			}
		}

		inline void stripSpecialTags(std::string& text)
		{
			stripThinkingBlocks(text);
			for (const auto& tag : stopTags())
			{
				replaceAll(text, tag, "");
			}
		}

		inline void normalizeUnicode(std::string& text)
		{
			replaceAll(text, "\\'", "'");
			replaceAll(text, "\xE2\x80\x98", "'");	 // left single quote
			replaceAll(text, "\xE2\x80\x99", "'");	 // right single quote
			replaceAll(text, "\xE2\x80\x9C", "\"");	 // left double quote
			replaceAll(text, "\xE2\x80\x9D", "\"");	 // right double quote
			replaceAll(text, "\xE2\x80\x93", "-");	 // en-dash
			replaceAll(text, "\xE2\x80\x94", "-");	 // em-dash
			replaceAll(text, "\xE2\x88\x92", "-");	 // unicode minus
			replaceAll(text, "\xE2\x80\xA6", "..."); // ellipsis
			replaceAll(text, "\xC2\xA0", " ");		 // non-breaking space
		}

		// Expands common English contractions while preserving leading capitalization
		// so stripping apostrophes for the SDF font never turns "didn't" into "didnt".
		inline std::string expandContractions(const std::string& input)
		{
			if (input.find('\'') == std::string::npos)
				return input;

			struct Rule
			{
				std::string_view from;
				std::string_view to;
			};

			static const Rule exactRules[] = {
				{"can't", "cannot"},		 {"won't", "will not"},		{"shan't", "shall not"},
				{"don't", "do not"},		 {"doesn't", "does not"},	{"didn't", "did not"},
				{"isn't", "is not"},		 {"aren't", "are not"},		{"wasn't", "was not"},
				{"weren't", "were not"},	 {"haven't", "have not"},	{"hasn't", "has not"},
				{"hadn't", "had not"},		 {"couldn't", "could not"}, {"wouldn't", "would not"},
				{"shouldn't", "should not"}, {"mustn't", "must not"},	{"mightn't", "might not"},
				{"it's", "it is"},			 {"that's", "that is"},		{"there's", "there is"},
				{"here's", "here is"},		 {"what's", "what is"},		{"who's", "who is"},
				{"where's", "where is"},	 {"let's", "let us"},		{"he's", "he is"},
				{"she's", "she is"},		 {"i'm", "I am"},			{"i've", "I have"},
				{"i'll", "I will"},			 {"i'd", "I would"},		{"you're", "you are"},
				{"you've", "you have"},		 {"you'll", "you will"},	{"we're", "we are"},
				{"we've", "we have"},		 {"we'll", "we will"},		{"they're", "they are"},
				{"they've", "they have"},	 {"they'll", "they will"},	{"he'll", "he will"},
				{"she'll", "she will"},		 {"it'll", "it will"},
			};

			std::string out;
			out.reserve(input.size() + 16);

			size_t i = 0;
			while (i < input.size())
			{
				if (std::isalpha(static_cast<unsigned char>(input[i])))
				{
					size_t start = i;
					while (i < input.size() && (std::isalpha(static_cast<unsigned char>(input[i])) || input[i] == '\''))
					{
						++i;
					}
					std::string word = input.substr(start, i - start);
					if (word.find('\'') == std::string::npos)
					{
						out += word;
						continue;
					}

					std::string lower = toLower(word);
					bool upperFirst = std::isupper(static_cast<unsigned char>(word[0])) != 0;
					bool matched = false;
					for (const auto& r : exactRules)
					{
						if (lower == r.from)
						{
							std::string repl(r.to);
							if (upperFirst && !repl.empty())
								repl[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(repl[0])));
							out += repl;
							matched = true;
							break;
						}
					}
					if (!matched)
					{
						// Suffix expansions for proper names or uncommon words (e.g. "Flint'll")
						if (lower.size() > 3 && lower.ends_with("n't"))
							out += word.substr(0, word.size() - 3) + " not";
						else if (lower.size() > 3 && lower.ends_with("'ll"))
							out += word.substr(0, word.size() - 3) + " will";
						else if (lower.size() > 3 && lower.ends_with("'ve"))
							out += word.substr(0, word.size() - 3) + " have";
						else if (lower.size() > 3 && lower.ends_with("'re"))
							out += word.substr(0, word.size() - 3) + " are";
						else
							out += word;
					}
				}
				else
				{
					out += input[i++];
				}
			}
			return out;
		}

		inline bool isAbbreviationDot(const std::string& text, size_t dotPos)
		{
			if (dotPos >= text.size() || text[dotPos] != '.')
				return false;

			// Part of ellipsis ("..." or "..")
			if ((dotPos > 0 && text[dotPos - 1] == '.') || (dotPos + 1 < text.size() && text[dotPos + 1] == '.'))
				return true;

			// Decimal number ("1.5")
			if (dotPos > 0 && dotPos + 1 < text.size() && std::isdigit(static_cast<unsigned char>(text[dotPos - 1])) &&
				std::isdigit(static_cast<unsigned char>(text[dotPos + 1])))
			{
				return true;
			}

			// Extract letters immediately before the dot
			size_t wStart = dotPos;
			while (wStart > 0 && std::isalpha(static_cast<unsigned char>(text[wStart - 1])))
				--wStart;
			if (wStart == dotPos)
				return false;

			// Single capital initial (e.g. "J. Vance")
			if (dotPos - wStart == 1 && std::isupper(static_cast<unsigned char>(text[wStart])))
				return true;

			std::string lowerWord = toLower(std::string_view(text).substr(wStart, dotPos - wStart));
			static const std::set<std::string_view> abbrevs = {
				"mr", "mrs", "ms",	"dr",  "st",  "capt", "cpt", "cmdr", "cdr", "gen", "adm",
				"lt", "col", "maj", "sgt", "cpl", "pvt",  "rev", "prof", "hon", "sr",  "jr",
				"vs", "no",	 "inc", "co",  "ltd", "etc",  "est", "fig",	 "vol", "mt",  "ft"};
			return abbrevs.count(lowerWord) > 0;
		}

		// Returns exclusive end offsets of complete sentences in `text`.
		// Respects honorific abbreviations, initials, decimals, ellipses, and
		// inline dialogue tags (e.g. `"Hold!" Drake barked.`).
		inline std::vector<size_t> findSentenceEnds(const std::string& text)
		{
			std::vector<size_t> ends;
			bool inQuote = false;

			for (size_t i = 0; i < text.size(); ++i)
			{
				char c = text[i];
				if (c == '"')
				{
					inQuote = !inQuote;
					continue;
				}
				if (c != '.' && c != '!' && c != '?')
					continue;

				if (c == '.' && isAbbreviationDot(text, i))
				{
					// Ellipsis at very end of string still ends the text cleanly
					bool isEllipsisEnd = (i > 0 && text[i - 1] == '.' &&
										  (i + 1 == text.size() || text[i + 1] == '"' || text[i + 1] == ')'));
					if (!isEllipsisEnd)
						continue;
				}

				size_t end = i + 1;
				bool closedQuote = false;
				while (end < text.size() &&
					   (text[end] == '"' || text[end] == ')' || text[end] == '!' || text[end] == '?'))
				{
					if (text[end] == '"')
					{
						inQuote = !inQuote;
						closedQuote = true;
					}
					++end;
				}

				// If still inside an unclosed quote and more text follows, wait for quote end.
				if (inQuote && end < text.size())
					continue;

				// Check next non-space character.
				size_t next = end;
				while (next < text.size() && (text[next] == ' ' || text[next] == '\t'))
					++next;

				// Dialogue tag continuation: `"Now!" Drake snapped.`
				if (closedQuote && next < text.size() && std::islower(static_cast<unsigned char>(text[next])))
				{
					i = end - 1;
					continue;
				}

				// Must end at string end or whitespace/newline boundary.
				if (end == text.size() || text[end] == ' ' || text[end] == '\t' || text[end] == '\n' ||
					text[end] == '\r')
				{
					ends.push_back(end);
					i = end - 1;
				}
			}

			return ends;
		}

		inline std::string balanceQuotes(std::string s)
		{
			size_t quotes = 0;
			for (char c : s)
			{
				if (c == '"')
					quotes++;
			}
			if (quotes % 2 != 0)
				s += '"';
			return s;
		}

		inline bool hasAlphabetic(std::string_view s)
		{
			for (char c : s)
			{
				if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
					return true;
			}
			return false;
		}

		// Trims `text` to complete sentence boundaries. When `maxSentences > 0`,
		// keeps at most that many sentences.
		inline std::string trimToCompleteSentence(const std::string& text, int maxSentences = 0)
		{
			if (text.empty() || !hasAlphabetic(text))
				return "";

			auto ends = findSentenceEnds(text);
			if (!ends.empty())
			{
				size_t pickIdx = (maxSentences > 0 && static_cast<size_t>(maxSentences) <= ends.size())
									 ? static_cast<size_t>(maxSentences - 1)
									 : (ends.size() - 1);
				std::string sub = text.substr(0, ends[pickIdx]);
				size_t lastNonSpace = sub.find_last_not_of(" \t\r\n");
				if (lastNonSpace != std::string::npos)
					sub.resize(lastNonSpace + 1);
				return balanceQuotes(sub);
			}

			// Fallback when the model never hit sentence punctuation before token cap.
			size_t lastSpace = text.rfind(' ');
			if (lastSpace != std::string::npos && lastSpace > 14)
			{
				std::string sub = text.substr(0, lastSpace);
				while (!sub.empty() && (sub.back() == ',' || sub.back() == ';' || sub.back() == ':' ||
										sub.back() == '-' || sub.back() == ' '))
				{
					sub.pop_back();
				}
				if (!sub.empty())
					return balanceQuotes(sub + ".");
			}

			return balanceQuotes(text + ".");
		}

		inline void canonicalizeLeaderName(std::string& text, const std::string& leader)
		{
			if (leader.empty() || leader == "White" || leader == "Black" || leader.size() > text.size())
				return;
			std::string lowerText = toLower(text);
			std::string lowerLeader = toLower(leader);

			size_t pos = 0;
			while ((pos = lowerText.find(lowerLeader, pos)) != std::string::npos)
			{
				bool validBefore = (pos == 0 || !std::isalpha(static_cast<unsigned char>(text[pos - 1])));
				size_t endPos = pos + lowerLeader.size();
				bool validAfter = (endPos == text.size() || !std::isalpha(static_cast<unsigned char>(text[endPos])));
				if (validBefore && validAfter)
				{
					text.replace(pos, leader.size(), leader);
				}
				pos += leader.size();
			}
		}

		inline void stripLeadingPrefix(std::string& text)
		{
			static const std::vector<std::string> prefixes = {"here is the next sentence:",
															  "here is the story:",
															  "here is one sentence:",
															  "here is a sentence:",
															  "here is the beat:",
															  "story continuation:",
															  "continuation:",
															  "story :",
															  "story:",
															  "narrator :",
															  "narrator:",
															  "paragraph:",
															  "assistant:",
															  "response:",
															  "output:",
															  "beat:",
															  "turn:",
															  "action:",
															  "scene:",
															  "outcome:",
															  "note:",
															  "epilogue:",
															  "opening:"};

			bool stripped = true;
			while (stripped)
			{
				stripped = false;
				size_t first = text.find_first_not_of(" \t\r\n");
				if (first == std::string::npos)
				{
					text.clear();
					return;
				}
				if (first > 0)
					text.erase(0, first);

				std::string lower = toLower(text);
				for (const auto& prefix : prefixes)
				{
					if (lower.starts_with(prefix))
					{
						text.erase(0, prefix.size());
						stripped = true;
						break;
					}
				}
			}
		}

		inline void stripLeadingListNumber(std::string& text)
		{
			if (text.empty() || text[0] < '0' || text[0] > '9')
				return;
			size_t nonDigit = text.find_first_not_of("0123456789");
			if (nonDigit == std::string::npos || nonDigit > 3)
				return;
			size_t after = nonDigit;
			if (text[after] == '.' || text[after] == ':' || text[after] == ')' || text[after] == '-')
				++after;
			if (after < text.size() && text[after] == ' ')
			{
				size_t nextWord = text.find_first_not_of(" \t", after);
				if (nextWord != std::string::npos)
					text.erase(0, nextWord);
			}
		}

		inline void collapseWhitespace(std::string& text)
		{
			std::string out;
			out.reserve(text.size());
			bool prevSpace = false;
			for (char c : text)
			{
				if (c == '\r' || c == '\n' || c == '\t' || c == ' ')
				{
					if (!prevSpace && !out.empty())
					{
						out += ' ';
						prevSpace = true;
					}
				}
				else
				{
					out += c;
					prevSpace = false;
				}
			}
			while (!out.empty() && out.back() == ' ')
				out.pop_back();
			text = std::move(out);
		}

		// Cleans raw model narrative output while keeping normal prose punctuation.
		inline std::string cleanNarrativeText(const std::string& raw, const std::string& whiteLeader = "",
											  const std::string& blackLeader = "", int maxSentences = 0)
		{
			std::string text = raw;
			stripSpecialTags(text);
			normalizeUnicode(text);

			replaceAll(text, "**", "");
			replaceAll(text, "__", "");
			replaceAll(text, "```", "");
			replaceAll(text, "`", "");
			replaceAll(text, "*", "");

			stripLeadingPrefix(text);

			size_t start = text.find_first_not_of(" \t\r\n*_#>-:;.,");
			if (start == std::string::npos)
				return "";
			size_t end = text.find_last_not_of(" \t\r\n*_#");
			text = text.substr(start, end - start + 1);

			stripLeadingListNumber(text);
			collapseWhitespace(text);

			if (!hasAlphabetic(text))
				return "";

			// Unwrap stray enclosing quotes only if the entire text is one quoted narration
			// without internal quotes (leave real short dialogue embedded inside prose intact).
			if (text.size() >= 2 && text.front() == '"' && text.back() == '"' && text.find('"', 1) == text.size() - 1)
			{
				std::string inner = text.substr(1, text.size() - 2);
				if (inner.size() >= 25)
					text = std::move(inner);
			}

			if (text[0] >= 'a' && text[0] <= 'z')
				text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));

			canonicalizeLeaderName(text, whiteLeader);
			canonicalizeLeaderName(text, blackLeader);

			return trimToCompleteSentence(text, maxSentences);
		}

		// Sanitizes text to strictly match WeirdEngine's 2D SDF font charset:
		// A-Z, a-z, 0-9, space, newline, and !"&_*()-=+?|.,:;
		inline std::string sanitizeForEngine(const std::string& raw, bool isFullSentence = true)
		{
			std::string text = raw;
			stripSpecialTags(text);
			normalizeUnicode(text);
			text = expandContractions(text);
			replaceAll(text, "'", "");
			replaceAll(text, "**", "");
			replaceAll(text, "__", "");

			std::string out;
			out.reserve(text.size());
			for (char c : text)
			{
				if (isEngineSafeChar(c))
					out += c;
			}

			if (!isFullSentence)
				return out;

			return cleanNarrativeText(out);
		}

		inline std::vector<std::string> tokenizeWordsLower(std::string_view text)
		{
			std::vector<std::string> words;
			std::string cur;
			for (char c : text)
			{
				if (std::isalnum(static_cast<unsigned char>(c)))
				{
					cur += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
				}
				else if (!cur.empty())
				{
					words.push_back(std::move(cur));
					cur.clear();
				}
			}
			if (!cur.empty())
				words.push_back(std::move(cur));
			return words;
		}

		inline bool isAlgebraicChessToken(std::string_view token)
		{
			// Exact castling notation
			if (token == "O-O" || token == "O-O-O" || token == "0-0" || token == "0-0-0")
				return true;

			// Exact 2-char square coordinate like e4, d5, h8 (skip common English words: none match [a-h][1-8])
			if (token.size() == 2 && token[0] >= 'a' && token[0] <= 'h' && token[1] >= '1' && token[1] <= '8')
				return true;

			// Piece SAN like Nf3, Qxf7, Bxc6+, Rd8#, Nbd7, exd5, e8=Q
			if (token.size() >= 3 && token.size() <= 6)
			{
				char first = token[0];
				bool piecePrefix = (first == 'N' || first == 'B' || first == 'R' || first == 'Q' || first == 'K');
				if (piecePrefix)
				{
					size_t idx = 1;
					if (idx < token.size() && token[idx] == 'x')
						++idx;
					if (idx + 1 < token.size() && token[idx] >= 'a' && token[idx] <= 'h' && token[idx + 1] >= '1' &&
						token[idx + 1] <= '8')
					{
						size_t tail = idx + 2;
						if (tail == token.size() ||
							(tail + 1 == token.size() && (token[tail] == '+' || token[tail] == '#')))
							return true;
					}
				}
				// Pawn capture SAN like exd5
				if (token.size() == 4 && first >= 'a' && first <= 'h' && token[1] == 'x' && token[2] >= 'a' &&
					token[2] <= 'h' && token[3] >= '1' && token[3] <= '8')
				{
					return true;
				}
			}
			return false;
		}

		inline bool containsChessJargon(const std::string& text, const std::string& setting = "")
		{
			static const std::set<std::string_view> banned = {
				"chess",	 "chessboard", "checkerboard", "pawn",		 "pawns",	   "rook",		 "rooks",
				"checkmate", "checkmated", "stalemate",	   "stalemated", "castling",   "castled",	 "grandmaster",
				"stockfish", "centipawn",  "centipawns",   "elo",		 "zugzwang",   "fianchetto", "backrank",
				"halfmove",	 "fullmove",   "chessman",	   "chessmen",	 "chesspiece", "enpassant"};

			std::string lowerSetting = toLower(setting);
			bool allowMedievalTitles = lowerSetting.find("medieval") != std::string::npos ||
									   lowerSetting.find("fantasy") != std::string::npos ||
									   lowerSetting.find("cathedral") != std::string::npos ||
									   lowerSetting.find("fairy") != std::string::npos ||
									   lowerSetting.find("knight") != std::string::npos ||
									   lowerSetting.find("kingdom") != std::string::npos;

			std::string lowerText = toLower(text);
			auto hasWholePhrase = [&](std::string_view phrase) -> bool
			{
				size_t pos = lowerText.find(phrase);
				while (pos != std::string::npos)
				{
					bool beforeOk = (pos == 0 || !std::isalpha(static_cast<unsigned char>(lowerText[pos - 1])));
					size_t endPos = pos + phrase.size();
					bool afterOk =
						(endPos == lowerText.size() || !std::isalpha(static_cast<unsigned char>(lowerText[endPos])));
					if (beforeOk && afterOk)
						return true;
					pos = lowerText.find(phrase, pos + 1);
				}
				return false;
			};
			if (hasWholePhrase("en passant") || hasWholePhrase("open file") || hasWholePhrase("open diagonal") ||
				hasWholePhrase("back rank"))
			{
				return true;
			}
			bool allowBoardNoun = lowerSetting.find("corporate") != std::string::npos ||
								  lowerSetting.find("boardroom") != std::string::npos ||
								  lowerSetting.find("kitchen") != std::string::npos ||
								  lowerSetting.find("culinary") != std::string::npos;
			if (!allowBoardNoun && hasWholePhrase("the board"))
				return true;

			auto words = tokenizeWordsLower(text);
			for (const auto& w : words)
			{
				if (banned.count(w) > 0)
					return true;
				if (!allowMedievalTitles && (w == "bishop" || w == "bishops" || w == "knight" || w == "knights"))
					return true;
			}

			// Case-sensitive scan for SAN notation tokens (e.g. e4, Nf3, O-O, Qxf7)
			size_t i = 0;
			while (i < text.size())
			{
				while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' || text[i] == '(' ||
										   text[i] == '[' || text[i] == '"'))
					++i;
				size_t start = i;
				while (i < text.size() && text[i] != ' ' && text[i] != '\t' && text[i] != '\n' && text[i] != ',' &&
					   text[i] != '.' && text[i] != ';' && text[i] != ':' && text[i] != ')' && text[i] != ']' &&
					   text[i] != '"' && text[i] != '!' && text[i] != '?')
					++i;
				if (i > start)
				{
					std::string_view tok(text.data() + start, i - start);
					if (isAlgebraicChessToken(tok))
						return true;
				}
				++i;
			}
			return false;
		}

		inline bool mentionsActor(const std::string& text, const std::string& leader)
		{
			if (leader.empty())
				return false;
			std::string lowerText = toLower(text);
			std::string lowerLeader = toLower(leader);
			if (lowerText.find(lowerLeader) != std::string::npos)
				return true;

			// Also accept distinctive surname / non-title word (e.g. "Flint" from "Captain Flint").
			static const std::set<std::string_view> genericTitles = {
				"the",		  "captain",  "admiral", "commodore", "commander", "general",	"marshal",
				"director",	  "agent",	  "chief",	 "chef",	  "judge",	   "lord",		"lady",
				"sir",		  "dame",	  "doctor",	 "professor", "master",	   "inspector", "detective",
				"warden",	  "sheriff",  "baron",	 "count",	  "duke",	   "warlord",	"archon",
				"inquisitor", "overseer", "counsel", "senator",	  "shogun",	   "ronin",		"operat"};

			auto parts = tokenizeWordsLower(leader);
			for (auto it = parts.rbegin(); it != parts.rend(); ++it)
			{
				if (it->size() >= 3 && genericTitles.count(*it) == 0)
				{
					size_t pos = lowerText.find(*it);
					while (pos != std::string::npos)
					{
						bool beforeOk = (pos == 0 || !std::isalpha(static_cast<unsigned char>(lowerText[pos - 1])));
						size_t endPos = pos + it->size();
						bool afterOk = (endPos == lowerText.size() ||
										!std::isalpha(static_cast<unsigned char>(lowerText[endPos])));
						if (beforeOk && afterOk)
							return true;
						pos = lowerText.find(*it, pos + 1);
					}
				}
			}
			return false;
		}

		inline float bigramJaccard(const std::string& a, const std::string& b)
		{
			auto wa = tokenizeWordsLower(a);
			auto wb = tokenizeWordsLower(b);
			if (wa.size() < 2 || wb.size() < 2)
				return 0.0f;

			std::set<std::string> sa, sb;
			for (size_t i = 0; i + 1 < wa.size(); ++i)
				sa.insert(wa[i] + " " + wa[i + 1]);
			for (size_t i = 0; i + 1 < wb.size(); ++i)
				sb.insert(wb[i] + " " + wb[i + 1]);

			size_t inter = 0;
			for (const auto& bg : sa)
			{
				if (sb.count(bg) > 0)
					++inter;
			}
			size_t uni = sa.size() + sb.size() - inter;
			return uni > 0 ? static_cast<float>(inter) / static_cast<float>(uni) : 0.0f;
		}

		struct ValidationResult
		{
			bool ok = false;
			bool hardFail = false; // true = never accept (chess leak, tag leak, empty)
			float score = 0.0f;
			std::string reason;
		};

		inline ValidationResult validateNarrative(const std::string& candidate,
												  const std::vector<std::string>& recentHistory,
												  const std::string& whiteLeader, const std::string& blackLeader,
												  const std::string& requiredActor = "",
												  const std::string& setting = "", bool requireBothActors = false,
												  bool isEpilogue = false)
		{
			ValidationResult res;
			if (candidate.size() < 16)
			{
				res.hardFail = true;
				res.reason = "too_short";
				return res;
			}

			size_t maxLen = isEpilogue ? 460 : 320;
			auto words = tokenizeWordsLower(candidate);
			if (words.size() < 4)
			{
				res.hardFail = true;
				res.reason = "too_few_words";
				return res;
			}

			if (candidate.find("<|") != std::string::npos || candidate.find("|>") != std::string::npos ||
				candidate.find("<start_of") != std::string::npos || candidate.find("<end_of") != std::string::npos)
			{
				res.hardFail = true;
				res.reason = "special_tag_leak";
				return res;
			}

			std::string lower = toLower(candidate);
			static const std::vector<std::string_view> leakedLabels = {
				"what just happened", "story so far", "write one ",	 "write 1-",   "write 2-",	 "phase:",
				"balance:",			  "forces:",	  "key memory:", "style cue:", " | move:",	 " | asset:",
				" | used:",			  "events:",	  "rivals:",	 "setting:",   "assistant:", "system:",
				"here is ",			  "sure, ",		  "certainly, ", "as an ai",   "i cannot"};
			for (auto lbl : leakedLabels)
			{
				if (lower.find(lbl) != std::string::npos)
				{
					res.hardFail = true;
					res.reason = "prompt_label_leak";
					return res;
				}
			}

			if (containsChessJargon(candidate, setting))
			{
				res.hardFail = true;
				res.reason = "chess_jargon_leak";
				return res;
			}

			// Detect degenerate internal repetition inside a single beat (same 4-gram repeated).
			if (words.size() >= 8)
			{
				std::set<std::string> seen4;
				for (size_t i = 0; i + 3 < words.size(); ++i)
				{
					std::string g = words[i] + " " + words[i + 1] + " " + words[i + 2] + " " + words[i + 3];
					if (!seen4.insert(g).second)
					{
						res.hardFail = true;
						res.reason = "internal_loop";
						return res;
					}
				}
			}

			float score = 1.0f;

			if (candidate.size() > maxLen)
			{
				score -= 0.25f;
				res.reason = "too_long";
			}

			char back = candidate.back();
			if (back != '.' && back != '!' && back != '?' && back != '"')
			{
				score -= 0.30f;
				res.reason = "unterminated";
			}

			bool hasWhite = mentionsActor(candidate, whiteLeader);
			bool hasBlack = mentionsActor(candidate, blackLeader);
			if (!requiredActor.empty() && !mentionsActor(candidate, requiredActor))
			{
				score -= 0.45f;
				res.reason = "missing_required_actor";
			}
			else if (requireBothActors && !(hasWhite && hasBlack))
			{
				score -= (hasWhite || hasBlack) ? 0.25f : 0.50f;
				res.reason = "missing_actor";
			}
			else if (!hasWhite && !hasBlack)
			{
				score -= 0.40f;
				res.reason = "no_actor_named";
			}

			if (lower.starts_with("the air ") || lower.starts_with("a palpable ") ||
				lower.starts_with("the only sound "))
			{
				score -= 0.35f;
				if (res.reason.empty())
					res.reason = "cliche_opener";
			}

			// Cross-turn anti-repetition check against last 3 beats
			size_t checkCount = std::min<size_t>(3, recentHistory.size());
			for (size_t k = 0; k < checkCount; ++k)
			{
				const std::string& prev = recentHistory[recentHistory.size() - 1 - k];
				if (toLower(prev) == lower)
				{
					res.hardFail = true;
					res.reason = "exact_duplicate";
					return res;
				}
				float jac = bigramJaccard(candidate, prev);
				if (jac >= 0.40f)
				{
					score -= 0.50f;
					res.reason = "high_overlap";
				}
				else if (jac >= 0.28f)
				{
					score -= 0.20f;
				}

				if (k == 0)
				{
					auto pw = tokenizeWordsLower(prev);
					if (words.size() >= 3 && pw.size() >= 3 && words[0] == pw[0] && words[1] == pw[1] &&
						words[2] == pw[2])
					{
						score -= 0.35f;
						res.reason = "repeated_opening";
					}
				}
			}

			res.score = std::clamp(score, 0.0f, 1.0f);
			res.ok = !res.hardFail && res.score >= 0.72f;
			return res;
		}
	} // namespace NarratorText
} // namespace wchess

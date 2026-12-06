#pragma once

// Curated genre packs, piece-to-asset role mapping, composed chess-to-story
// event translation (preserving blunders, promotions, brilliancies, trades,
// and tactics), deterministic Match State Card tracking, and neutral few-shot
// examples tailored for tiny (0.5B-3B) instruct LLMs.
//
// All generated strings avoid apostrophes and chess jargon so prompts stay
// cleanly aligned with WeirdEngine's SDF font charset and storytelling rules.

#include "chess/ChessTypes.h"
#include "narrator/TextUtils.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace wchess
{
	struct PieceAssets
	{
		std::string pawn = "forward scout";
		std::string knight = "flanking rider";
		std::string bishop = "lookout";
		std::string rook = "heavy anchor";
		std::string queen = "star asset";
		std::string king = "leader";

		const std::string& forType(PieceType t) const
		{
			switch (t)
			{
				case PieceType::Pawn:
					return pawn;
				case PieceType::Knight:
					return knight;
				case PieceType::Bishop:
					return bishop;
				case PieceType::Rook:
					return rook;
				case PieceType::Queen:
					return queen;
				case PieceType::King:
					return king;
				default:
					return pawn;
			}
		}
	};

	struct GenrePack
	{
		std::string id;
		std::string label;
		std::string setting;
		std::string tone;
		std::vector<std::string> whiteRivals;
		std::vector<std::string> blackRivals;
		PieceAssets assets;
		std::vector<std::string> keywords;
	};

	namespace StoryWorld
	{
		inline std::string withArticle(const std::string& noun)
		{
			if (noun.empty())
				return "a unit";
			char c = static_cast<char>(std::tolower(static_cast<unsigned char>(noun[0])));
			bool vowel = (c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u');
			return std::string(vowel ? "an " : "a ") + noun;
		}

		inline const std::vector<GenrePack>& allGenrePacks()
		{
			static const std::vector<GenrePack> packs = {
				{"pirates",
				 "Pirate Armada",
				 "rain-lashed Caribbean strait between jagged reefs and rival warships",
				 "salty, tense, swashbuckling",
				 {"Captain Avery", "Admiral Drake", "Quartermaster Vane", "Captain Calder"},
				 {"Commodore Vance", "Captain Flint", "Corsair Moretti", "Admiral Sterling"},
				 {"deckhand", "boarding skiff", "crows-nest gunner", "broadside cannon", "flagship", "captain"},
				 {"pirate", "ship", "sea", "ocean", "caribbean", "fleet", "captain", "admiral", "commodore", "corsair",
				  "naval", "sail", "galleon", "harbor", "reef", "stormy waters"}},

				{"courtroom",
				 "High-Stakes Courtroom",
				 "wood-paneled supreme courtroom packed with hushed jurors and flashing press lenses",
				 "sharp, dramatic, legal thriller",
				 {"Counselor Mercer", "Prosecutor Reyes", "Attorney Ashford", "Advocate Lin"},
				 {"Defense Counsel Vance", "Barrister Crane", "Attorney Morales", "Counselor Graves"},
				 {"junior clerk", "surprise witness", "legal precedent", "subpoena filing", "star counsel", "verdict"},
				 {"court", "trial", "lawyer", "judge", "jury", "attorney", "prosecutor", "verdict", "legal", "law"}},

				{"culinary",
				 "Culinary Showdown",
				 "steaming midnight stadium kitchen under harsh spotlights and ticking brass timers",
				 "fiery, sensory, competitive",
				 {"Chef Laurent", "Chef Sato", "Chef Bellini", "Chef Moreau"},
				 {"Chef Navarro", "Chef Kovak", "Chef Delgado", "Chef Brandt"},
				 {"prep cook", "bold spice twist", "plating garnish", "roasting station", "signature dish",
				  "tasting panel"},
				 {"cook", "chef", "kitchen", "culinary", "bakery", "baker", "food", "dish", "restaurant", "recipe",
				  "dinner", "sauce", "flavor"}},

				{"cyberpunk",
				 "Cyberpunk Heist",
				 "rain-slicked neon server spire high above a humming megacity grid",
				 "sleek, paranoid, noir sci-fi",
				 {"Cipher Kael", "Runner Nyx", "Proxy Soren", "Operator Voss"},
				 {"Handler Brandt", "Sentinel Volkov", "Agent Morales", "Architect Kane"},
				 {"street runner", "ghost proxy", "signal jammer", "icebreaker rig", "core daemon", "mainframe"},
				 {"cyber", "hacker", "neon", "server", "data", "matrix", "drone", "megacity", "netrunner", "ai",
				  "algorithm", "grid", "synth"}},

				{"samurai",
				 "Feudal Samurai Duel",
				 "misty cedar mountain pass outside a lantern-lit wooden fortress at dusk",
				 "austere, poetic, razor-sharp",
				 {"Lord Takeda", "General Hiroshi", "Master Kenji", "Warden Haruto"},
				 {"Warlord Kuroda", "Lord Masaru", "Ronin Daichi", "General Ren"},
				 {"foot retainer", "swift outrider", "longbow archer", "iron gate guard", "champion blade", "warlord"},
				 {"samurai", "shogun", "katana", "feudal", "dojo", "ronin", "clan", "bamboo", "temple", "ninjas",
				  "martial"}},

				{"corporate",
				 "Corporate Takeover",
				 "glass penthouse boardroom overlooking a foggy financial district before market close",
				 "icy, cutthroat, razor-witted",
				 {"Director Holloway", "Founder Patel", "VP Sterling", "Executive Chen"},
				 {"Chairman Sinclair", "Raider Thorne", "Managing Partner Kane", "Director Alvarez"},
				 {"junior analyst", "insider leak", "contract clause", "hostile bid", "flagship division",
				  "board seat"},
				 {"corporate", "company", "ceo", "boardroom", "stock", "merger", "bank", "office", "business", "trade",
				  "bureaucratic", "wall street"}},

				{"space_opera",
				 "Orbital Fleet Clash",
				 "shattered asteroid ring lit by the crimson glow of a dying binary star",
				 "sweeping, crisp, tactical sci-fi",
				 {"Commander Orlov", "Admiral Solas", "Captain Lyra", "Marshal Tarek"},
				 {"Admiral Krell", "Overlord Vesper", "Commander Stryker", "Legate Drakos"},
				 {"recon drone", "interceptor wing", "sensor frigate", "orbital railgun", "dreadnought",
				  "command bridge"},
				 {"space", "star", "orbit", "galaxy", "planet", "asteroid", "spaceship", "starship", "sci-fi", "alien",
				  "nebula", "cosmos", "laser"}},

				{"wild_west",
				 "Wild West Standoff",
				 "sun-bleached desert rail town where shutters slam shut beneath a rising dust haze",
				 "gritty, terse, western",
				 {"Marshal Boone", "Sheriff Cole", "Ranger Wyatt", "Deputy Hale"},
				 {"Outlaw Jesse", "Bandit Radek", "Gunslinger Slade", "Boss McGraw"},
				 {"lookout hand", "fast rider", "rooftop rifle", "armored stagecoach", "top gunslinger", "town badge"},
				 {"west", "cowboy", "sheriff", "marshal", "outlaw", "saloon", "desert", "gunslinger", "frontier",
				  "bandit", "canyon", "duel at noon"}},

				{"gothic",
				 "Gothic Estate",
				 "candlelit cliffside manor rattling under autumn thunder and creeping ivy",
				 "brooding, eerie, atmospheric",
				 {"Lady Evelina", "Doctor Valen", "Warden Corvus", "Heir Julian"},
				 {"Count Malakor", "Baroness Lilith", "Lord Blackwood", "Curator Graves"},
				 {"lantern keeper", "crypt hound", "belltower watcher", "iron reliquary", "elder phantom",
				  "ancestral seal"},
				 {"gothic", "vampire", "ghost", "manor", "horror", "haunted", "crypt", "curse", "monster", "undead",
				  "paranormal", "midnight"}},

				{"noir",
				 "Noir Detective Case",
				 "smoke-stained harbor precinct and wet cobblestone alleys at two in the morning",
				 "hardboiled, moody, clever",
				 {"Detective Marlowe", "Inspector Cross", "Sergeant Nolan", "Sleuth Mara"},
				 {"Syndicate Boss Moretti", "Fixer Gable", "Broker Vane", "Kingpin Conti"},
				 {"beat informant", "alley tail", "wiretap tip", "ledger file", "key witness", "airtight alibi"},
				 {"noir", "detective", "mystery", "crime", "murder", "mafia", "gangster", "police", "heist", "thief",
				  "alley", "case"}},

				{"fantasy",
				 "High Fantasy Siege",
				 "windswept obsidian bridge spanning a glowing canyon before a citadel spire",
				 "vivid, mythic, adventurous",
				 {"Archmage Lyanna", "Warden Gideon", "Captain Rowan", "Ranger Elara"},
				 {"Sorcerer Balthazar", "Warlord Malakor", "Magister Vesper", "Champion Kael"},
				 {"shieldbearer", "windrider", "sun weaver", "stone sentinel", "archmage", "crown banner"},
				 {"fantasy", "magic", "wizard", "mage", "dragon", "elf", "dwarf", "sword", "kingdom", "realm",
				  "sorcerer", "citadel", "castle", "medieval", "gladiator", "myth", "god"}},

				{"steampunk",
				 "Steampunk Skyships",
				 "brass dockyards suspended inside drifting coal clouds above Victorian spires",
				 "inventive, adventurous, brassy",
				 {"Captain Whitmore", "Inventor Ada", "Navigator Finch", "Artificer Cole"},
				 {"Commodore Hargreaves", "Baroness Volkov", "Chief Engineer Crag", "Admiral Locke"},
				 {"boiler crew", "glider scout", "tesla arc mast", "brass turret", "sky dreadnought", "main helm"},
				 {"steampunk", "steam", "brass", "clockwork", "airship", "victorian", "dirigible", "gear", "zeppelin"}},

				{"espionage",
				 "Cold War Espionage",
				 "snow-dusted embassy plaza and crowded midnight train terminals across divided Berlin",
				 "subtle, icy, suspenseful",
				 {"Agent Sterling", "Station Chief Miller", "Envoy Claire", "Operative Novak"},
				 {"Handler Rostov", "Colonel Volkov", "Asset Orlova", "Director Petrov"},
				 {"dead-drop courier", "double agent", "cipher analyst", "safe house", "station chief", "deep cover"},
				 {"spy", "espionage", "agent", "embassy", "cold war", "berlin", "cipher", "secret", "assassin",
				  "intel"}},

				{"deep_sea",
				 "Deep-Sea Expedition",
				 "crushing pitch-black abyssal trench lit only by twin salvage sub floodlights",
				 "claustrophobic, awe-struck, taut",
				 {"Captain Alvarez", "Pilot Jonas", "Diver Maeve", "Lead Scientist Park"},
				 {"Director Vance", "Commander Krell", "Salvager Pike", "Captain Thorne"},
				 {"sonar buoy", "mini-sub", "tether probe", "hull bulkhead", "mothership rig", "pressure lock"},
				 {"deep sea", "submarine", "abyss", "trench", "diver", "underwater", "kraken", "salvage"}},

				{"arctic",
				 "Arctic Outpost Race",
				 "howling whiteout glacier ridge between crevasses and flickering amber radio towers",
				 "stark, tense, survivalist",
				 {"Guide Astrid", "Captain Erikson", "Scout Torin", "Doctor Halvorsen"},
				 {"Expedition Lead Brandt", "Tracker Kovak", "Major Sokolov", "Guide Fenrik"},
				 {"sled scout", "ridge runner", "flare watcher", "supply depot", "heavy snowcat", "base camp"},
				 {"arctic", "snow", "ice", "glacier", "blizzard", "polar", "winter", "frost", "mountain", "tundra"}},

				{"dark_fairy",
				 "Twisted Fairy Tale",
				 "moonlit glass orchard bordered by whispering briar walls and forgotten stone wells",
				 "whimsical, eerie, fable-like",
				 {"Weaver Clara", "Piper Rowan", "Keeper Bramble", "Miller Thomas"},
				 {"Lady Thistle", "Tinker Mordecai", "Witch Morwen", "Lord Cinder"},
				 {"briar sprite", "trickster fox", "mirror weaver", "thorn hedge", "velvet enchantress", "golden key"},
				 {"fairy", "fable", "witch", "forest", "woods", "goblin", "enchant", "tale", "curse", "spell", "comedy",
				  "absurd"}},
			};
			return packs;
		}

		inline const GenrePack& pickRandomGenrePack(std::mt19937_64& rng)
		{
			const auto& packs = allGenrePacks();
			std::uniform_int_distribution<size_t> dist(0, packs.size() - 1);
			return packs[dist(rng)];
		}

		inline const GenrePack* findGenrePackById(std::string_view id)
		{
			for (const auto& p : allGenrePacks())
			{
				if (p.id == id)
					return &p;
			}
			return nullptr;
		}

		inline const GenrePack& neutralFallbackPack()
		{
			static const GenrePack neutral = {
				"neutral",
				"Rivalry",
				"contested arena of wits and nerve",
				"grounded, vivid, tense",
				{"Rowan", "Elena", "Julian", "Mara"},
				{"Vance", "Soren", "Dorian", "Klara"},
				{"opening move", "swift feint", "sharp angle", "stronghold", "strongest card", "core stance"},
				{}};
			return neutral;
		}

		inline const GenrePack& inferGenrePackFromPremise(const std::string& premise)
		{
			const auto& packs = allGenrePacks();
			std::string lower = NarratorText::toLower(premise);
			int bestScore = 0;
			size_t bestIdx = 0;
			for (size_t i = 0; i < packs.size(); ++i)
			{
				int score = 0;
				for (const auto& kw : packs[i].keywords)
				{
					if (lower.find(kw) != std::string::npos)
						score += (kw.size() >= 6) ? 2 : 1;
				}
				if (score > bestScore)
				{
					bestScore = score;
					bestIdx = i;
				}
			}
			if (bestScore > 0)
				return packs[bestIdx];

			return neutralFallbackPack();
		}

		inline void pickProceduralRivals(const GenrePack& pack, std::mt19937_64& rng, std::string& whiteLeader,
										 std::string& blackLeader)
		{
			if (!pack.whiteRivals.empty() && !pack.blackRivals.empty())
			{
				std::uniform_int_distribution<size_t> dW(0, pack.whiteRivals.size() - 1);
				std::uniform_int_distribution<size_t> dB(0, pack.blackRivals.size() - 1);
				whiteLeader = pack.whiteRivals[dW(rng)];
				blackLeader = pack.blackRivals[dB(rng)];
				if (whiteLeader == blackLeader && pack.blackRivals.size() > 1)
					blackLeader = pack.blackRivals[(dB(rng) + 1) % pack.blackRivals.size()];
				return;
			}
			whiteLeader = "Rowan";
			blackLeader = "Vance";
		}

		// Parses a 6-line setup output ("PAWN: ...\nKNIGHT: ...\n...") produced by a
		// GBNF-constrained LLM call for custom premises. Any invalid or chess-word slot
		// falls back cleanly to `fallback`.
		inline PieceAssets parseAssetSheet(const std::string& raw, const PieceAssets& fallback)
		{
			PieceAssets out = fallback;
			auto cleanSlot = [](std::string s) -> std::string
			{
				NarratorText::stripSpecialTags(s);
				NarratorText::normalizeUnicode(s);
				std::string cleaned;
				for (char c : s)
				{
					if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == ' ' || c == '-')
						cleaned += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
				}
				NarratorText::collapseWhitespace(cleaned);
				// Trim leading article if model included one
				if (cleaned.starts_with("the "))
					cleaned.erase(0, 4);
				else if (cleaned.starts_with("an "))
					cleaned.erase(0, 3);
				else if (cleaned.starts_with("a "))
					cleaned.erase(0, 2);
				while (!cleaned.empty() && (cleaned.front() == '-' || cleaned.back() == '-'))
				{
					if (cleaned.front() == '-')
						cleaned.erase(cleaned.begin());
					if (!cleaned.empty() && cleaned.back() == '-')
						cleaned.pop_back();
				}
				if (cleaned.size() < 3 || cleaned.size() > 26)
					return "";
				if (NarratorText::containsChessJargon(cleaned, ""))
					return "";
				static const std::set<std::string_view> badSlots = {
					"queen", "king",  "pawn",  "rook", "knight", "bishop", "piece",	 "meet",  "meeting", "clash",
					"vibe",	 "shock", "duo",   "solo", "pair",	 "first",  "second", "third", "last",	 "next",
					"same",	 "time",  "thing", "good", "bad",	 "big",	   "small",	 "new",	  "old",	 "best",
					"worst", "real",  "move",  "step", "play",	 "game",   "turn",	 "start", "end",	 "win",
					"lose",	 "make",  "take",  "give", "look",	 "see",	   "come",	 "go",	  "one",	 "two"};
				if (badSlots.count(cleaned) > 0)
					return "";
				// Reject exact copied few-shot phrases
				if (cleaned == "spatula flip" || cleaned == "cheeky joke" || cleaned == "sizzling grill" ||
					cleaned == "secret burger" || cleaned == "kitchen pride" || cleaned == "tiny gear" ||
					cleaned == "mainspring pin")
					return "";
				return cleaned;
			};

			std::istringstream iss(raw);
			std::string line;
			while (std::getline(iss, line))
			{
				size_t colon = line.find(':');
				if (colon == std::string::npos)
					continue;
				std::string key = NarratorText::toLower(line.substr(0, colon));
				NarratorText::collapseWhitespace(key);
				std::string val = cleanSlot(line.substr(colon + 1));
				if (val.empty())
					continue;

				if (key == "small" || key == "pawn" || key == "minor" || key == "scout")
					out.pawn = val;
				else if (key == "knight" || key == "trick")
					out.knight = val;
				else if (key == "bishop" || key == "angle")
					out.bishop = val;
				else if (key == "rook" || key == "heavy")
					out.rook = val;
				else if (key == "ace" || key == "queen" || key == "star")
					out.queen = val;
				else if (key == "prize" || key == "king" || key == "core")
					out.king = val;
			}
			return out;
		}

		inline bool isNotableMove(const MoveAnnotation& ann)
		{
			const TacticInfo& t = ann.tactics;
			return ann.gameEnded || t.checkmate || t.stalemate || t.draw || t.check || t.doubleCheck ||
				   t.discoveredCheck || t.promotion || ann.move.isPromotion || ann.hasCapture || ann.move.isCapture ||
				   ann.move.isCastling || t.castling || t.fork || t.pin || t.skewer || t.discoveredAttack ||
				   ann.quality == MoveQuality::Blunder || ann.quality == MoveQuality::Brilliant ||
				   ann.quality == MoveQuality::Mistake || ann.quality == MoveQuality::Miss ||
				   std::abs(ann.winChanceDelta) >= 0.15f;
		}

		// Moves dramatic enough to narrate immediately even before Black replies.
		inline bool isImmediateFlushMove(const MoveAnnotation& ann)
		{
			const TacticInfo& t = ann.tactics;
			if (ann.gameEnded || t.checkmate || t.stalemate || t.draw)
				return true;
			if (ann.quality == MoveQuality::Blunder || ann.quality == MoveQuality::Brilliant)
				return true;
			if (ann.move.isPromotion || t.promotion)
				return true;
			if (t.check || t.doubleCheck || t.discoveredCheck)
				return true;
			if ((ann.hasCapture || ann.move.isCapture) && ann.pieceCaptured == PieceType::Queen)
				return true;
			if (std::abs(ann.winChanceDelta) >= 0.20f)
				return true;
			if (ann.quality == MoveQuality::Mistake && ann.impact >= ImpactLevel::Major)
				return true;
			return false;
		}

		inline int simplePhase(const MoveAnnotation& ann)
		{
			// 0 = Opening, 1 = Middlegame, 2 = Endgame
			int totalPieces = ann.whitePieces + ann.blackPieces;
			if (totalPieces > 0)
			{
				if (totalPieces <= 10 || (!ann.whiteHasQueen && !ann.blackHasQueen && totalPieces <= 14))
					return 2;
				if (ann.fullMoveNumber <= 6 && totalPieces >= 28)
					return 0;
				return 1;
			}
			if (ann.fullMoveNumber <= 6)
				return 0;
			if (ann.fullMoveNumber >= 28)
				return 2;
			return 1;
		}

		inline const char* phaseName(const MoveAnnotation& ann)
		{
			int p = simplePhase(ann);
			if (p == 0)
				return "Opening";
			if (p == 2)
				return "Endgame";
			return "Middlegame";
		}

		// Composed chess-to-story translation: preserves move quality (blunders,
		// mistakes, brilliancies, misses, forced escapes) even on captures/checks,
		// covers promotions/trades/tactics, uses genre-specific asset nouns, and
		// never outputs apostrophes or chess jargon.
		inline std::string describeMoveEvent(const MoveAnnotation& ann, const std::string& moverName,
											 const std::string& enemyName, const PieceAssets& assets)
		{
			(void)moverName;
			const TacticInfo& t = ann.tactics;
			const std::string& moved = assets.forType(ann.pieceMoved);
			const std::string& captured = assets.forType(ann.pieceCaptured);
			const std::string& enemyKing = assets.king;

			const int moverPieces = (ann.mover == Color::White) ? ann.whitePieces : ann.blackPieces;
			const bool loneSurvivor = (moverPieces > 0 && moverPieces <= 2);
			const bool isCapture = ann.hasCapture || ann.move.isCapture || t.capture;
			const bool isPromo = ann.move.isPromotion || t.promotion;
			const bool isBlunder = (ann.quality == MoveQuality::Blunder);
			const bool isMistake = (ann.quality == MoveQuality::Mistake);
			const bool isMiss = (ann.quality == MoveQuality::Miss);
			const bool isBrilliant = (ann.quality == MoveQuality::Brilliant);

			// 1. Game-ending states
			if (t.checkmate || (ann.gameEnded && ann.gameState == GameState::Checkmate))
			{
				if (t.backRank)
					return "trapped " + enemyName + " against the very edge with the " + moved +
						   " and sealed total victory.";
				return "landed the decisive finishing move with the " + moved + ", leaving " + enemyName +
					   " completely defeated.";
			}
			if (t.stalemate || (ann.gameEnded && ann.gameState == GameState::Stalemate))
			{
				if (ann.winChanceBefore >= 0.65f || ann.impact == ImpactLevel::Critical)
					return "had victory in hand, yet boxed " + enemyName +
						   " into an unintended total deadlock, throwing the win into a bitter tie.";
				return "locked the contest into a sudden standstill, forcing an even draw with " + enemyName + ".";
			}
			if (t.draw || (ann.gameEnded && ann.gameState != GameState::Ongoing))
			{
				if (ann.gameState == GameState::ThreefoldRepetition)
					return "repeated the same wary stand-off until both sides accepted a draw.";
				if (ann.gameState == GameState::InsufficientMaterial)
					return "fought down to exhausted remnants, too spent for either side to win.";
				return "reached a weary deadlock with " + enemyName + " and ended without a winner.";
			}

			// 2. Promotion (massive dramatic escalation!)
			if (isPromo)
			{
				const std::string& promoted = assets.forType(ann.move.promotion);
				std::string s = "pushed " + withArticle(moved) + " all the way through";
				if (isCapture)
					s += ", taking out the rival " + captured;
				s += " and transforming it into a brand-new " + promoted;
				if (t.check)
					s += ", immediately threatening " + enemyName + " directly";
				if (isBlunder)
					s += ", though overextending into a costly trap";
				return s + ".";
			}

			// 3. Castling
			if (ann.move.isCastling || t.castling)
			{
				std::string s =
					"tucked the " + assets.king + " safely behind the " + assets.rook + " to fortify the home side";
				if (isBlunder || isMistake)
					s += ", stepping straight into mounting danger from " + enemyName;
				return s + ".";
			}

			// 4. Brilliant sacrifice
			if (isBrilliant)
			{
				if (isCapture)
					return "pulled off a daring sacrifice, launching the " + moved + " to knock out the rival " +
						   captured + " while leaving it brazenly exposed to seize control.";
				return "made a brilliant gamble, thrusting the " + moved +
					   " straight into danger as a calculated bait that turned the contest upside down.";
			}

			// 5. Blunder (ALWAYS surfaced first so captures/checks never disguise a disaster!)
			if (isBlunder)
			{
				std::string severity =
					(ann.impact == ImpactLevel::Critical) ? "catastrophic blunder" : "severe blunder";
				if (isCapture)
				{
					return "committed a " + severity + ": greedily grabbed the rival " + captured + " with the " +
						   moved + ", walking straight into ruin against " + enemyName + ".";
				}
				if (t.check)
				{
					return "committed a " + severity + ": lashed out at " + enemyName + " with the " + moved +
						   " recklessly, giving away a massive opening.";
				}
				if (loneSurvivor)
				{
					return "stumbled alone into a corner with no safe way out, handing " + enemyName +
						   " a decisive advantage.";
				}
				if (t.hangsPiece)
				{
					return "committed a " + severity + ", carelessly leaving the " + moved + " wide open for " +
						   enemyName + " to claim for nothing.";
				}
				return "committed a " + severity + " with the " + moved + ", collapsing the position in favor of " +
					   enemyName + ".";
			}

			// 6. Core action phrase (captures, trades, checks, or tactics)
			std::string base;
			if (isCapture)
			{
				int capVal = pieceValue(ann.pieceCaptured);
				int movVal = pieceValue(ann.pieceMoved);

				if (ann.isQueenTrade)
				{
					base = "crashed the " + moved + " head-on into the rival " + captured +
						   ", taking both top assets off the stage together";
				}
				else if (t.enPassant || ann.move.isEnPassant)
				{
					base = "sprung a sneaky side-snare with " + withArticle(moved) + ", catching the passing rival " +
						   captured + " off guard";
				}
				else if (loneSurvivor)
				{
					base = "struck back alone in desperation, eliminating the rival " + captured + " to buy time";
				}
				else if (ann.pieceCaptured == PieceType::Queen)
				{
					base = "brought down the prized " + captured + " of " + enemyName + " using the " + moved;
				}
				else if (ann.isRecapture)
				{
					base = "hit straight back with the " + moved + ", knocking out the rival " + captured +
						   " in immediate payback";
				}
				else if (ann.isTrade)
				{
					base = "traded " + withArticle(moved) + " directly for the rival " + captured + " in an even clash";
				}
				else if (capVal > movVal)
				{
					base = "scored a huge upset, using " + withArticle(moved) + " to knock out the far stronger " +
						   captured + " of " + enemyName;
				}
				else if (capVal >= 300)
				{
					base = "snatched an undefended " + captured + " from " + enemyName + " with the " + moved;
				}
				else
				{
					base = "picked off " + withArticle(captured) + " belonging to " + enemyName + " with the " + moved;
				}
			}
			else if (t.doubleCheck)
			{
				base = "hit " + enemyName + " with a sudden twin threat against the " + enemyKing +
					   " from two angles at once";
			}
			else if (t.discoveredCheck)
			{
				base = "pulled the " + moved + " aside to unmask a sudden direct strike at the " + enemyKing + " of " +
					   enemyName;
			}
			else if (t.check)
			{
				if (loneSurvivor)
					base = "fired off a desperate counter-threat at " + enemyName + " with the " + moved;
				else
					base = "pressed straight at the " + enemyKing + " of " + enemyName + " with the " + moved +
						   ", forcing an urgent answer";
			}
			else if (t.fork)
			{
				base = "split the focus of " + enemyName + " with the " + moved +
					   ", threatening two valuable targets at the same moment";
			}
			else if (t.skewer)
			{
				base = "drove the " + moved + " through the front line of " + enemyName +
					   ", forcing a valuable target aside to expose what hid behind it";
			}
			else if (t.discoveredAttack)
			{
				base =
					"shifted the " + moved + " aside to reveal a hidden threat waiting behind it against " + enemyName;
			}
			else if (t.pin)
			{
				base = "locked a rival asset frozen in place with the " + moved + ", warning " + enemyName +
					   " not to move it";
			}

			// If we built a core tactical/capture phrase, append any secondary quality/check modifier!
			if (!base.empty())
			{
				if (isCapture && (t.doubleCheck || t.discoveredCheck || t.check))
					base += " while throwing " + enemyName + " onto the back foot under direct threat";
				else if (isCapture && t.fork)
					base += " and immediately threatened two more targets";

				if (isMistake)
					base += ", though the move carried a painful flaw that gave " + enemyName + " room to punish it";
				else if (isMiss)
					base += ", missing an even cleaner winning shot";
				else if (t.hangsPiece)
					base += ", leaving the " + moved + " exposed";
				else if (ann.quality == MoveQuality::Forced)
					base += " as the only viable escape";

				return base + ".";
			}

			// 7. Quiet (non-capture, non-check, non-tactic) moves
			if (ann.quality == MoveQuality::Forced)
			{
				if (loneSurvivor)
					return "slipped into the lone safe pocket left, barely escaping " + enemyName + ".";
				return "had only one workable reply, hurrying the " + moved + " into place to stay alive.";
			}

			if (isMiss)
				return "played quietly with the " + moved + ", missing a golden chance to pull ahead of " + enemyName +
					   ".";

			if (isMistake)
			{
				if (loneSurvivor)
					return "backed alone into a tighter corner, giving up precious breathing room.";
				if (t.hangsPiece)
					return "slipped up and left the " + moved + " unguarded before " + enemyName + ".";
				return "misjudged the move with the " + moved + ", handing a clear opening to " + enemyName + ".";
			}

			if (loneSurvivor || ann.pieceMoved == PieceType::King)
			{
				if (loneSurvivor)
				{
					if (ann.quality == MoveQuality::Inaccuracy)
						return "stepped alone onto shaky ground as " + enemyName + " closed in.";
					return "slipped aside alone, carefully dodging the reach of " + enemyName + ".";
				}
				if (ann.quality == MoveQuality::Inaccuracy)
					return "exposed the " + assets.king + " awkwardly with a shaky step.";
				return "repositioned the " + assets.king + " cautiously to stay poised.";
			}

			int phase = simplePhase(ann);
			if (ann.quality == MoveQuality::Inaccuracy)
				return "nudged the " + moved + " to a slightly awkward spot, conceding a small edge.";

			if (phase == 0)
			{
				if (ann.quality == MoveQuality::Best || ann.quality == MoveQuality::Excellent ||
					ann.quality == MoveQuality::Great)
					return "calmly brought " + withArticle(moved) + " into play, testing the early pace.";
				return "made a quiet opening step with " + withArticle(moved) + ", feeling out " + enemyName + ".";
			}

			if (phase == 2)
			{
				if (ann.quality == MoveQuality::Best || ann.quality == MoveQuality::Excellent ||
					ann.quality == MoveQuality::Great)
					return "tightened the late-stage squeeze, sliding the " + moved + " into a sharp spot.";
				return "kept probing late with the " + moved + ", looking for a crack.";
			}

			// Middlegame quiet move
			if (ann.quality == MoveQuality::Best || ann.quality == MoveQuality::Excellent ||
				ann.quality == MoveQuality::Great)
				return "repositioned the " + moved + " cleanly to build pressure without rushing.";
			return "adjusted the " + moved + " steadily, keeping watch on " + enemyName + ".";
		}

		// Formats one move as a compact telegraphic tag line (NOT a prose sentence) so
		// tiny LLMs must write fresh setting-authentic verbs instead of parroting input.
		inline std::string formatTelegraphicMove(const MoveAnnotation& ann, const std::string& actor,
												 const std::string& enemy, const PieceAssets& assets,
												 const std::string& tag = "")
		{
			const TacticInfo& t = ann.tactics;
			const std::string& moved = assets.forType(ann.pieceMoved);
			const std::string& captured = assets.forType(ann.pieceCaptured);
			const int moverPieces = (ann.mover == Color::White) ? ann.whitePieces : ann.blackPieces;
			const bool lone = (moverPieces > 0 && moverPieces <= 2);
			const bool isCap = ann.hasCapture || ann.move.isCapture || t.capture;
			const bool isPromo = ann.move.isPromotion || t.promotion;

			std::string line = "- " + tag + actor + " | ";

			if (t.checkmate || (ann.gameEnded && ann.gameState == GameState::Checkmate))
				return line + "FINISHING BLOW | used: " + moved + " | vs: " + enemy +
					   (t.backRank ? " | trapped at edge, total victory" : " | total victory");
			if (t.stalemate || (ann.gameEnded && ann.gameState == GameState::Stalemate))
				return line + ((ann.winChanceBefore >= 0.65f || ann.impact == ImpactLevel::Critical)
								   ? "UNINTENDED DEADLOCK | threw away sure win into bitter tie"
								   : "SUDDEN DEADLOCK | frozen draw");
			if (t.draw || (ann.gameEnded && ann.gameState != GameState::Ongoing))
				return line + "DRAW | exhausted standoff, no victor";

			if (isPromo)
			{
				line += "PROMOTION | " + moved + " becomes new " + assets.forType(ann.move.promotion);
				if (isCap)
					line += " | removed: " + captured;
				if (t.check)
					line += " | direct threat on " + enemy;
				return line;
			}
			if (ann.move.isCastling || t.castling)
			{
				line += "FORTIFY | sheltered " + assets.king + " behind " + assets.rook;
				if (ann.quality == MoveQuality::Blunder || ann.quality == MoveQuality::Mistake)
					line += " | risky error";
				return line;
			}
			if (ann.quality == MoveQuality::Brilliant)
			{
				line += "BRILLIANT SACRIFICE | bait: " + moved;
				if (isCap)
					line += " | removed: " + captured;
				return line + " | seized initiative";
			}
			if (ann.quality == MoveQuality::Blunder)
			{
				line += (ann.impact == ImpactLevel::Critical) ? "CATASTROPHIC BLUNDER" : "SEVERE BLUNDER";
				line += " | used: " + moved;
				if (isCap)
					line += " | greedy grab of: " + captured;
				else if (t.hangsPiece)
					line += " | left unguarded";
				return line + " | result: disastrous mistake favoring " + enemy;
			}

			if (isCap)
			{
				if (ann.isQueenTrade)
					line += "MUTUAL CLASH | both " + moved + " knocked out together";
				else if (t.enPassant || ann.move.isEnPassant)
					line += "SNEAKY SNARE | used: " + moved + " | took: " + captured;
				else if (ann.pieceCaptured == PieceType::Queen)
					line += "MAJOR TAKEDOWN | used: " + moved + " | destroyed prized: " + captured + " of " + enemy;
				else if (ann.isRecapture)
					line += "REPRISAL | used: " + moved + " | took back: " + captured;
				else if (ann.isTrade)
					line += "EVEN TRADE | swapped " + moved + " for " + captured;
				else if (pieceValue(ann.pieceCaptured) > pieceValue(ann.pieceMoved))
					line += "UPSET STRIKE | smaller " + moved + " took out " + captured;
				else
					line += (lone ? "DESPERATE STRIKE" : "CAPTURE") + std::string(" | used: ") + moved +
							" | removed: " + captured;

				if (t.doubleCheck || t.discoveredCheck || t.check)
					line += " | + direct threat on " + enemy + " " + assets.king;
				else if (t.fork)
					line += " | + dual threat";
			}
			else if (t.doubleCheck)
				line +=
					"TWIN THREAT | used: " + moved + " | pressured " + enemy + " " + assets.king + " from two angles";
			else if (t.discoveredCheck)
				line += "UNMASKED THREAT | shifted: " + moved + " | exposed " + enemy + " " + assets.king;
			else if (t.check)
				line += (lone ? "DESPERATE THREAT" : "DIRECT THREAT") + std::string(" | used: ") + moved +
						" | forced " + enemy + " to defend";
			else if (t.fork)
				line += "DUAL THREAT | used: " + moved + " | threatened two targets at once";
			else if (t.skewer)
				line += "PIERCING THREAT | used: " + moved + " | forced target aside to expose behind";
			else if (t.discoveredAttack)
				line += "HIDDEN THREAT | shifted: " + moved + " | uncovered strike behind";
			else if (t.pin)
				line += "LOCKDOWN | used: " + moved + " | froze rival asset in place";
			else if (ann.quality == MoveQuality::Forced)
				line += (lone ? "LONE ESCAPE" : "ONLY REPLY") + std::string(" | asset: ") + moved;
			else if (ann.quality == MoveQuality::Miss)
				line += "MISSED CHANCE | asset: " + moved + " | let golden opening slip";
			else if (ann.quality == MoveQuality::Mistake)
				line +=
					"MISTAKE | asset: " + moved + (t.hangsPiece ? " | left exposed" : (" | gave opening to " + enemy));
			else if (lone)
				line += "SOLO EVASION | dodging " + enemy + " alone";
			else
			{
				int ph = simplePhase(ann);
				const char* verb = (ph == 0) ? "OPENING MOVE" : (ph == 2 ? "ENDGAME PROBE" : "POSITIONING");
				const char* qual = (ann.quality == MoveQuality::Inaccuracy)
									   ? "slightly awkward"
									   : ((ann.quality == MoveQuality::Best || ann.quality == MoveQuality::Excellent)
											  ? "sharp, confident"
											  : "steady, measured");
				std::string zone;
				if (ann.move.from != ann.move.to)
				{
					int f = ann.move.to.file;
					int rankDist = std::abs(ann.move.to.rank - ann.move.from.rank);
					if (f == 0 || f == 7)
						zone = " | style: offbeat side-edge nudge";
					else if (f == 1 || f == 6)
						zone = " | style: indirect flank step";
					else if (ann.pieceMoved == PieceType::Pawn && rankDist == 2)
						zone = " | style: bold front-and-center push";
					else
						zone = " | style: direct central step";
				}
				line += std::string(verb) + " | asset: " + moved + zone + " | quality: " + qual;
			}

			if (isCap || t.check || t.fork || t.pin || t.skewer)
			{
				if (ann.quality == MoveQuality::Mistake)
					line += " | flaw: gave " + enemy + " counterplay";
				else if (ann.quality == MoveQuality::Miss)
					line += " | missed stronger shot";
				else if (t.hangsPiece)
					line += " | left " + moved + " exposed";
			}
			return line;
		}

		// Formats a batch of 1-4 moves into compact telegraphic tags for the LLM.
		inline std::string formatBatchConflict(const std::vector<MoveAnnotation>& moves, const std::string& whiteLeader,
											   const std::string& blackLeader, const PieceAssets& assets)
		{
			if (moves.empty())
				return "";

			if (moves.size() == 1)
			{
				const auto& m = moves[0];
				const std::string& actor = (m.mover == Color::White) ? whiteLeader : blackLeader;
				const std::string& enemy = (m.mover == Color::White) ? blackLeader : whiteLeader;
				return formatTelegraphicMove(m, actor, enemy, assets);
			}

			if (moves.size() == 2)
			{
				const auto& m0 = moves[0];
				const auto& m1 = moves[1];
				const std::string& a0 = (m0.mover == Color::White) ? whiteLeader : blackLeader;
				const std::string& e0 = (m0.mover == Color::White) ? blackLeader : whiteLeader;
				const std::string& a1 = (m1.mover == Color::White) ? whiteLeader : blackLeader;
				const std::string& e1 = (m1.mover == Color::White) ? blackLeader : whiteLeader;

				bool big0 =
					isImmediateFlushMove(m0) || m0.hasCapture || m0.tactics.fork || m0.tactics.pin || m0.tactics.skewer;
				bool big1 =
					isImmediateFlushMove(m1) || m1.hasCapture || m1.tactics.fork || m1.tactics.pin || m1.tactics.skewer;

				std::string tag0 = (big0 && !big1) ? "[KEY] " : ((!big0 && big1) ? "[setup] " : "");
				std::string tag1 = (big1 && !big0) ? "[KEY] " : ((!big1 && big0) ? "[setup] " : "");

				return formatTelegraphicMove(m0, a0, e0, assets, tag0) + "\n" +
					   formatTelegraphicMove(m1, a1, e1, assets, tag1);
			}

			// 3+ moves batched (quiet buildup optionally ending in a notable move)
			std::vector<std::string> whiteQuietAssets;
			std::vector<std::string> blackQuietAssets;
			std::vector<const MoveAnnotation*> notable;

			auto pushUnique = [](std::vector<std::string>& vec, const std::string& item)
			{
				if (std::find(vec.begin(), vec.end(), item) == vec.end())
					vec.push_back(item);
			};

			for (const auto& m : moves)
			{
				if (isNotableMove(m))
					notable.push_back(&m);
				else if (m.mover == Color::White)
					pushUnique(whiteQuietAssets, assets.forType(m.pieceMoved));
				else
					pushUnique(blackQuietAssets, assets.forType(m.pieceMoved));
			}

			auto joinList = [](const std::vector<std::string>& items) -> std::string
			{
				if (items.empty())
					return "position";
				if (items.size() == 1)
					return items[0];
				return items[0] + " + " + items[1];
			};

			if (!notable.empty())
			{
				std::string out;
				if (!whiteQuietAssets.empty() || !blackQuietAssets.empty())
					out += "- [setup] Brief maneuvering (" + whiteLeader + ": " + joinList(whiteQuietAssets) + ")\n";
				size_t startIdx = notable.size() > 2 ? notable.size() - 2 : 0;
				for (size_t i = startIdx; i < notable.size(); ++i)
				{
					const auto& m = *notable[i];
					const std::string& actor = (m.mover == Color::White) ? whiteLeader : blackLeader;
					const std::string& enemy = (m.mover == Color::White) ? blackLeader : whiteLeader;
					if (!out.empty() && out.back() != '\n')
						out += "\n";
					out += formatTelegraphicMove(m, actor, enemy, assets, "[KEY] ");
				}
				return out;
			}

			return "- " + whiteLeader + " | QUIET BUILDUP | assets: " + joinList(whiteQuietAssets) + "\n- " +
				   blackLeader + " | QUIET REPLY | assets: " + joinList(blackQuietAssets);
		}

		inline std::string formatFallbackProse(const std::vector<MoveAnnotation>& moves, const std::string& whiteLeader,
											   const std::string& blackLeader, const PieceAssets& assets)
		{
			if (moves.empty())
				return whiteLeader + " and " + blackLeader + " held their gaze in silence.";

			if (moves.size() == 1)
			{
				const auto& m = moves[0];
				const std::string& actor = (m.mover == Color::White) ? whiteLeader : blackLeader;
				const std::string& enemy = (m.mover == Color::White) ? blackLeader : whiteLeader;
				return actor + " " + describeMoveEvent(m, actor, enemy, assets);
			}

			const auto& last = moves.back();
			const auto& prev = moves[moves.size() - 2];
			const std::string& a0 = (prev.mover == Color::White) ? whiteLeader : blackLeader;
			const std::string& e0 = (prev.mover == Color::White) ? blackLeader : whiteLeader;
			const std::string& a1 = (last.mover == Color::White) ? whiteLeader : blackLeader;
			const std::string& e1 = (last.mover == Color::White) ? blackLeader : whiteLeader;
			return a0 + " " + describeMoveEvent(prev, a0, e0, assets) + " In answer, " + a1 + " " +
				   describeMoveEvent(last, a1, e1, assets);
		}

		inline std::string pickBeatFocus(int turnIndex, bool hasBigEvent, bool isOpening)
		{
			if (isOpening && !hasBigEvent)
			{
				static const char* openCues[] = {
					"Show both characters actively doing their named move in one crisp sentence.",
					"Use each named asset in a concrete physical action fitting the tone (one sentence).",
					"Show one character making an active first gesture and the other reacting (one sentence)."};
				return openCues[static_cast<size_t>(turnIndex) % 3];
			}
			if (hasBigEvent)
			{
				static const char* bigCues[] = {
					"Focus on sharp physical action and immediate fallout in 1-2 short sentences.",
					"Show the strike and the stunned reaction in 1-2 short sentences.",
					"Focus directly on the turning point with vivid, setting-specific imagery in 1-2 short sentences.",
					"Include one crisp spoken line (under 8 words) in quotes alongside the action."};
				return bigCues[static_cast<size_t>(turnIndex) % 4];
			}
			static const char* midCues[] = {"Show tight tactical pressure in one vivid sentence.",
											"Use one sensory detail from the surroundings alongside the movement.",
											"Focus on how the rivals read each other in one crisp sentence."};
			return midCues[static_cast<size_t>(turnIndex) % 3];
		}

		// Deterministic compact Match State Card so the LLM always knows who is winning,
		// momentum swings, remaining assets, and major past milestones even beyond the
		// rolling chat window. Zero extra LLM cost.
		class StateTracker
		{
		public:
			void reset()
			{
				m_hasEval = false;
				m_lastWhiteEvalCp = 0;
				m_lastWhiteWin = 0.5f;
				m_lastShiftNote.clear();
				m_milestones.clear();
				m_whiteQueenLostLogged = false;
				m_blackQueenLostLogged = false;
			}

			void recordMove(const MoveAnnotation& ann, const std::string& whiteLeader, const std::string& blackLeader,
							const PieceAssets& assets)
			{
				int whiteEvalCp = (ann.mover == Color::White) ? ann.evalAfterCp : -ann.evalAfterCp;
				float whiteWin = (ann.mover == Color::White) ? ann.winChanceAfter : (1.0f - ann.winChanceAfter);

				m_lastShiftNote.clear();
				if (m_hasEval)
				{
					bool whiteWasLeading = m_lastWhiteEvalCp > 150;
					bool blackWasLeading = m_lastWhiteEvalCp < -150;
					bool whiteNowLeading = whiteEvalCp > 150;
					bool blackNowLeading = whiteEvalCp < -150;

					if (blackWasLeading && whiteNowLeading)
					{
						m_lastShiftNote = "Tables turned sharply in favor of " + whiteLeader + ".";
						pushMilestone("Move " + std::to_string(ann.fullMoveNumber) + ": momentum flipped to " +
									  whiteLeader);
					}
					else if (whiteWasLeading && blackNowLeading)
					{
						m_lastShiftNote = "Tables turned sharply in favor of " + blackLeader + ".";
						pushMilestone("Move " + std::to_string(ann.fullMoveNumber) + ": momentum flipped to " +
									  blackLeader);
					}
					else if (std::abs(ann.winChanceDelta) >= 0.20f)
					{
						bool gainedByWhite = (whiteWin > m_lastWhiteWin);
						const std::string& beneficiary = gainedByWhite ? whiteLeader : blackLeader;
						m_lastShiftNote = "Sudden swing toward " + beneficiary + ".";
					}
				}
				m_lastWhiteEvalCp = whiteEvalCp;
				m_lastWhiteWin = whiteWin;
				m_hasEval = true;

				const std::string& actor = (ann.mover == Color::White) ? whiteLeader : blackLeader;
				const std::string& enemy = (ann.mover == Color::White) ? blackLeader : whiteLeader;

				if ((ann.hasCapture || ann.move.isCapture) && ann.pieceCaptured == PieceType::Queen)
				{
					bool& logged = (ann.mover == Color::White) ? m_blackQueenLostLogged : m_whiteQueenLostLogged;
					if (!logged)
					{
						logged = true;
						pushMilestone("Move " + std::to_string(ann.fullMoveNumber) + ": " + enemy + " lost the " +
									  assets.queen);
					}
				}
				else if (ann.move.isPromotion || ann.tactics.promotion)
				{
					pushMilestone("Move " + std::to_string(ann.fullMoveNumber) + ": " + actor + " gained a new " +
								  assets.forType(ann.move.promotion));
				}
				else if (ann.quality == MoveQuality::Brilliant)
				{
					pushMilestone("Move " + std::to_string(ann.fullMoveNumber) + ": " + actor +
								  " pulled off a daring sacrifice");
				}
				else if (ann.quality == MoveQuality::Blunder && ann.impact == ImpactLevel::Critical)
				{
					pushMilestone("Move " + std::to_string(ann.fullMoveNumber) + ": " + actor +
								  " suffered a catastrophic blunder");
				}
			}

			std::string formatStateCard(const MoveAnnotation& latestAnn, const std::string& whiteLeader,
										const std::string& blackLeader, const PieceAssets& assets,
										bool narrativeResourcesOnly = false) const
			{
				int whiteEvalCp =
					m_hasEval ? m_lastWhiteEvalCp
							  : ((latestAnn.mover == Color::White) ? latestAnn.evalAfterCp : -latestAnn.evalAfterCp);

				std::string balance;
				int absCp = std::abs(whiteEvalCp);
				const std::string& leader = (whiteEvalCp >= 0) ? whiteLeader : blackLeader;
				if (absCp < 70)
					balance = "Even";
				else if (absCp < 175)
					balance = "Slight edge for " + leader;
				else if (absCp < 350)
					balance = "Clear lead for " + leader;
				else if (absCp < 650)
					balance = "Commanding lead for " + leader;
				else
					balance = "Overwhelming lead for " + leader;

				std::string card = "Phase: " + std::string(phaseName(latestAnn)) + " (move " +
								   std::to_string(latestAnn.fullMoveNumber) + ") | Balance: " + balance;

				// Force summary only when piece counts were populated
				if (latestAnn.whitePieces > 0 || latestAnn.blackPieces > 0)
				{
					auto describeSide = [&](const std::string& name, int count, bool hasQueen) -> std::string
					{
						if (count <= 1)
							return name + " completely alone, dodging to survive";
						if (count == 2)
							return name + " down to one lone ally, fighting solo to survive";
						if (narrativeResourcesOnly)
						{
							std::string tier =
								(count >= 12) ? "fresh and confident" : (count >= 6 ? "tested" : "running low");
							std::string qNote = hasQueen ? (assets.queen + " ready") : (assets.queen + " spent");
							return name + " " + tier + " (" + qNote + ")";
						}
						std::string tier = (count >= 12) ? "full strength" : (count >= 6 ? "trimmed" : "scarce");
						std::string qNote = hasQueen ? (assets.queen + " active") : (assets.queen + " gone");
						return name + " " + tier + " (" + std::to_string(count) + " left, " + qNote + ")";
					};

					bool wHasQ = latestAnn.whitePieces <= 2 ? false : latestAnn.whiteHasQueen;
					bool bHasQ = latestAnn.blackPieces <= 2 ? false : latestAnn.blackHasQueen;
					card += "\nForces: " + describeSide(whiteLeader, latestAnn.whitePieces, wHasQ) + "; " +
							describeSide(blackLeader, latestAnn.blackPieces, bHasQ);
				}

				if (!m_lastShiftNote.empty())
					card += "\nShift: " + m_lastShiftNote;

				if (!m_milestones.empty())
				{
					card += "\nKey memory: ";
					for (size_t i = 0; i < m_milestones.size(); ++i)
					{
						if (i > 0)
							card += "; ";
						card += m_milestones[i];
					}
					card += ".";
				}

				return card;
			}

		private:
			void pushMilestone(const std::string& note)
			{
				m_milestones.push_back(note);
				if (m_milestones.size() > 2)
					m_milestones.erase(m_milestones.begin());
			}

			bool m_hasEval = false;
			int m_lastWhiteEvalCp = 0;
			float m_lastWhiteWin = 0.5f;
			std::string m_lastShiftNote;
			std::vector<std::string> m_milestones;
			bool m_whiteQueenLostLogged = false;
			bool m_blackQueenLostLogged = false;
		};

		struct FewShotTurn
		{
			std::string user;
			std::string assistant;
		};

		// Two neutral, domain-distinct examples (rival clockmakers) so tiny models
		// learn exact format, length, actor grounding, and restraint without copying
		// nouns into the live story setting.
		inline const std::vector<FewShotTurn>& neutralFewShotExamples()
		{
			static const std::vector<FewShotTurn> examples = {
				{"Setting: quiet brass clockmakers workshop in winter rain (Example only)\n"
				 "Phase: Opening (move 1) | Balance: Even\n"
				 "Events:\n"
				 "- Bram | QUIET OPENING | asset: tiny gear | quality: sharp, disciplined\n"
				 "- Vera | QUIET OPENING | asset: mainspring pin | quality: steady, cautious\n"
				 "Style cue: Keep it calm and observant in one concise sentence.",
				 "Bram set a gleaming brass gear beside the oil lamp while Vera measured him across the bench and "
				 "eased a fresh mainspring pin into place."},

				{"Setting: quiet brass clockmakers workshop in winter rain (Example only)\n"
				 "Phase: Middlegame (move 14) | Balance: Clear lead for Vera\n"
				 "Shift: Sudden swing toward Vera.\n"
				 "Events:\n"
				 "- [setup] Vera | POSITIONING | asset: pendulum arm | quality: steady, cautious\n"
				 "- [KEY] Bram | SEVERE BLUNDER | used: master chronometer | greedy grab of: balance wheel | result: "
				 "disastrous mistake favoring Vera\n"
				 "Style cue: Show the strike and the stunned reaction in 1-2 short sentences.",
				 "After Vera steadied her pendulum arm, Bram lunged rashly for the spare balance wheel and tipped his "
				 "master chronometer off true. He froze as the chimes stuttered out of beat, handing Vera control of "
				 "the trial."}};
			return examples;
		}
	} // namespace StoryWorld
} // namespace wchess

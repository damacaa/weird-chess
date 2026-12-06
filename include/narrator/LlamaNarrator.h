#pragma once

// Stage-2 narrator: uses llama.cpp to generate serialized fiction grounded in
// live chess match state. Tuned specifically for tiny (0.5B-3B) instruct GGUFs:
//   - Proper special-token tokenization (parse_special = true, BOS dedup)
//   - Native Jinja chat template rendering via llama-common (enable_thinking = false)
//     supporting Gemma 4 (<|turn>/<turn|>), Gemma 2 (<start_of_turn>), Llama 3,
//     Qwen2.5/3, SmolLM, Phi, Mistral, plus clean family fallback
//   - Structured genre packs + piece-to-asset role mapping (and 1-shot GBNF
//     asset-sheet generation for custom user premises)
//   - Composed chess-to-story translation (blunders, promotions, brilliancies,
//     trades, recaptures, checks, tactics) + deterministic Match State Card
//   - Multi-turn chat history with neutral few-shot examples and KV prefix caching
//   - Logit-bias blocking of unmistakable chess words & markdown syntax
//   - Cross-turn DRY n-gram penalty seeded from prior prose (never hurting names)
//   - GBNF grammar for structured rival name & asset-sheet setup calls
//   - Lightweight validation + retry loop before committing to history (prevents
//     context poisoning)
//   - Quiet-move cadence batching (2 quiet turns merge into 1 crisp beat; major
//     events flush immediately)
//
// Runs strictly on the NarratorThread worker.

#include "llama.h"
#ifdef WEIRDCHESS_HAS_LLAMA_COMMON
#include "chat.h"
#endif

#include "chess/AnnotationWriter.h"
#include "chess/ChessTypes.h"
#include "config.h"
#include "narrator/INarrator.h"
#include "narrator/StoryStream.h"
#include "narrator/StoryWorld.h"
#include "narrator/TextUtils.h"
#include <weird-engine/Logger.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace wchess
{
	class LlamaNarrator : public INarrator
	{
	public:
		LlamaNarrator()
		{
			reseedRng();
		}

		~LlamaNarrator() override
		{
			unload();
		}

		std::string name() const override
		{
			return "llama";
		}

		void cancel() override
		{
			m_cancel.store(true);
		}

		void setPremise(const std::string& premise) override
		{
			std::lock_guard<std::mutex> lock(m_configMutex);
			m_configuredPremise = premise;
			m_setting = premise;
		}

		std::string getPremise() const override
		{
			std::lock_guard<std::mutex> lock(m_configMutex);
			return m_activePremise.empty() ? m_configuredPremise : m_activePremise;
		}

		void setSeed(int64_t seed) override
		{
			std::lock_guard<std::mutex> lock(m_configMutex);
			m_configuredSeed = seed;
			reseedRngLocked();
		}

		int64_t getSeed() const override
		{
			std::lock_guard<std::mutex> lock(m_configMutex);
			return m_configuredSeed;
		}

		std::vector<std::string> getStoryHistory() const override
		{
			std::vector<std::string> fullHistory;
			if (!m_activePremise.empty())
				fullHistory.push_back(m_activePremise);
			fullHistory.insert(fullHistory.end(), m_storyHistory.begin(), m_storyHistory.end());
			return fullHistory;
		}

		void setDevice(const std::string& device, int gpuLayers = 99)
		{
			m_device = NarratorText::toLower(device);
			m_gpuLayers = std::max(0, gpuLayers);
		}

		std::string getDevice() const
		{
			return m_device;
		}

		int getGpuLayers() const
		{
			return m_gpuLayers;
		}

		void setThreadCount(int threads)
		{
			m_threadCount = std::max(1, threads);
		}

		int getThreadCount() const
		{
			return m_threadCount;
		}

		void setQuietBatching(bool enabled)
		{
			m_enableQuietBatching = enabled;
		}

		void reset() override
		{
			m_pendingMoves.clear();
			m_cancel.store(false);
			m_storyHistory.clear();
			m_turnHistory.clear();
			m_cachedPromptTokens.clear();
			m_stateTracker.reset();
			m_turnIndex = 0;
			{
				std::lock_guard<std::mutex> lock(m_configMutex);
				m_activePremise.clear();
				m_introUserPrompt.clear();
				if (!m_configuredPremise.empty())
					m_setting = m_configuredPremise;
				reseedRngLocked();
			}
			if (m_ctx)
			{
				llama_memory_clear(llama_get_memory(m_ctx), true);
			}
		}

		static std::string cleanNarrativeText(const std::string& raw, const std::string& whiteLeader = "",
											  const std::string& blackLeader = "", int maxSentences = 0)
		{
			return NarratorText::cleanNarrativeText(raw, whiteLeader, blackLeader, maxSentences);
		}

		static std::string sanitizeForEngine(const std::string& raw, bool isFullSentence = true)
		{
			return NarratorText::sanitizeForEngine(raw, isFullSentence);
		}

		static std::string trimToCompleteSentence(const std::string& text, int maxSentences = 0)
		{
			return NarratorText::trimToCompleteSentence(text, maxSentences);
		}

		bool load(const std::string& modelPath)
		{
			if (modelPath.empty())
			{
				WeirdEngine::Logger::error("[LlamaNarrator] Error: Model path is empty.");
				return false;
			}

			std::error_code ec;
			if (!std::filesystem::exists(modelPath, ec))
			{
				WeirdEngine::Logger::error("[LlamaNarrator] Error: File does not exist: " + modelPath +
										   " (error: " + ec.message() + ")");
				return false;
			}

			auto fileSize = std::filesystem::file_size(modelPath, ec);
			WeirdEngine::Logger::log("[LlamaNarrator] Initializing GGUF model: " + modelPath + " (" +
									 std::to_string(fileSize / (1024 * 1024)) + " MB)");

			unload();
			m_cancel.store(false);

			llama_log_set(quietLlamaLog, nullptr);
			llama_backend_init();

			llama_model_params modelParams = llama_model_default_params();
			bool useGpu = (m_device == "gpu" || m_device == "cuda" || m_device == "vulkan");
			modelParams.n_gpu_layers = useGpu ? m_gpuLayers : 0;
			m_model = llama_model_load_from_file(modelPath.c_str(), modelParams);
			if (!m_model)
			{
				WeirdEngine::Logger::error("[LlamaNarrator] Error: llama_model_load_from_file failed for: " +
										   modelPath);
				return false;
			}

			m_vocab = llama_model_get_vocab(m_model);
			if (!m_vocab)
			{
				WeirdEngine::Logger::error("[LlamaNarrator] Error: Failed to retrieve vocabulary from model.");
				llama_model_free(m_model);
				m_model = nullptr;
				return false;
			}

			llama_context_params ctxParams = llama_context_default_params();
			int32_t trainCtx = llama_model_n_ctx_train(m_model);
			m_ctxCapacity = (trainCtx > 0) ? std::min<uint32_t>(2048, static_cast<uint32_t>(trainCtx)) : 2048;
			ctxParams.n_ctx = m_ctxCapacity;
			ctxParams.n_batch = std::min<uint32_t>(512, m_ctxCapacity);
			ctxParams.n_threads = m_threadCount > 0 ? m_threadCount : 4;
			int hwThreads = static_cast<int>(std::thread::hardware_concurrency());
			ctxParams.n_threads_batch = hwThreads > 0 ? std::max(hwThreads, ctxParams.n_threads) : 8;
			ctxParams.flash_attn_type = LLAMA_FLASH_ATTN_TYPE_ENABLED;
			ctxParams.no_perf = true;

			m_ctx = llama_init_from_model(m_model, ctxParams);
			if (!m_ctx)
			{
				WeirdEngine::Logger::error("[LlamaNarrator] Error: llama_init_from_model failed.");
				llama_model_free(m_model);
				m_model = nullptr;
				return false;
			}

			const char* rawTmpl = llama_model_chat_template(m_model, nullptr);
			m_isChatModel = (rawTmpl != nullptr && rawTmpl[0] != '\0');
			m_rawChatTemplate = m_isChatModel ? std::string(rawTmpl) : "";

#ifdef WEIRDCHESS_HAS_LLAMA_COMMON
			if (m_isChatModel)
			{
				try
				{
					m_chatTemplates = common_chat_templates_init(m_model, "");
				}
				catch (const std::exception& e)
				{
					WeirdEngine::Logger::warning(std::string("[LlamaNarrator] Jinja template init warning: ") +
												 e.what());
					m_chatTemplates.reset();
				}
			}
#endif

			buildBannedTokenBiases();

			m_loadedPath = modelPath;
			int64_t seedSnap = getSeed();
			WeirdEngine::Logger::log(
				"[LlamaNarrator] GGUF model ready (n_ctx=" + std::to_string(m_ctxCapacity) +
				", threads=" + std::to_string(ctxParams.n_threads) +
				", device=" + (useGpu ? ("gpu (" + std::to_string(modelParams.n_gpu_layers) + " layers)") : "cpu") +
				", chat=" + std::string(m_isChatModel ? "yes" : "no") +
#ifdef WEIRDCHESS_HAS_LLAMA_COMMON
				", jinja=" + std::string(m_chatTemplates ? "on" : "fallback") +
#else
				", jinja=off" +
#endif
				", logit_biases=" + std::to_string(m_proseLogitBiases.size()) +
				", seed=" + (seedSnap >= 0 ? std::to_string(seedSnap) : "random") + ")");
			return true;
		}

		bool isLoaded() const
		{
			return m_model != nullptr && m_ctx != nullptr;
		}

		static std::string formatMoveLog(const MoveAnnotation& ann)
		{
			std::string colorStr = (ann.mover == Color::White) ? "White" : "Black";
			std::string qualityStr = qualityName(ann.quality);
			std::string evalStr = AnnotationWriter::formatScore(ann.evalAfterCp);
			int winPct = static_cast<int>(std::round(ann.winChanceAfter * 100.0f));

			std::string result = colorStr + " played " + (ann.san.empty() ? "?" : ann.san) + " [" + qualityStr +
								 " | eval: " + evalStr + " | win: " + std::to_string(winPct) + "%]";
			if (!ann.title.empty() && ann.title != qualityStr)
				result += " (" + ann.title + ")";
			return result;
		}

		void narrateIntro(StoryStream& out) override
		{
			m_cancel.store(false);
			m_storyHistory.clear();
			m_turnHistory.clear();
			m_pendingMoves.clear();
			m_stateTracker.reset();
			m_turnIndex = 0;

			std::string configuredPremise;
			{
				std::lock_guard<std::mutex> lock(m_configMutex);
				configuredPremise = m_configuredPremise;
				reseedRngLocked();
			}

			m_whiteLeader = "Rowan";
			m_blackLeader = "Vance";

			bool needPremiseCharacterExtract = false;
			if (!configuredPremise.empty())
			{
				const GenrePack& pack = StoryWorld::inferGenrePackFromPremise(configuredPremise);
				m_genreId = pack.id;
				m_genreLabel = pack.label;
				m_tone = pack.tone;
				m_assets = pack.assets;
				m_setting = trimTrailingSentencePunct(configuredPremise);

				bool hasExplicitVs = (configuredPremise.find(" vs ") != std::string::npos ||
									  configuredPremise.find(" vs. ") != std::string::npos ||
									  configuredPremise.find(" VS ") != std::string::npos ||
									  configuredPremise.find(" versus ") != std::string::npos ||
									  configuredPremise.find(" against ") != std::string::npos);
				extractLeaderNames(configuredPremise, m_whiteLeader, m_blackLeader);
				if (!hasExplicitVs || m_whiteLeader == "White" || m_blackLeader == "Black" ||
					m_whiteLeader == m_blackLeader)
				{
					needPremiseCharacterExtract = true;
					std::string fallbackW, fallbackB;
					StoryWorld::pickProceduralRivals(pack, m_rng, fallbackW, fallbackB);
					if (m_whiteLeader == "White")
						m_whiteLeader = fallbackW;
					if (m_blackLeader == "Black" || m_blackLeader == m_whiteLeader)
						m_blackLeader = fallbackB;
				}
			}
			else
			{
				const GenrePack& pack = StoryWorld::pickRandomGenrePack(m_rng);
				m_genreId = pack.id;
				m_genreLabel = pack.label;
				m_tone = pack.tone;
				m_assets = pack.assets;
				m_setting = pack.setting;
				StoryWorld::pickProceduralRivals(pack, m_rng, m_whiteLeader, m_blackLeader);
			}

			if (!isLoaded())
			{
				std::string intro =
					configuredPremise.empty()
						? (m_whiteLeader + " and " + m_blackLeader + " faced off inside a " + m_setting + ".")
						: ensureSentenceTerminated(configuredPremise);
				setActivePremise(intro);
				out.append(sanitizeForEngine(intro));
				out.setStatus(StoryStatus::Idle);
				WeirdEngine::Logger::log("==================== [Story Opening Premise] ====================");
				WeirdEngine::Logger::log("[Story Premise (Fallback)] " + intro);
				return;
			}

			out.setStatus(StoryStatus::Generating);

			// Setup step A1: for free-form custom premises without an explicit "vs"/"and" separator,
			// extract the two actual characters from the premise via GBNF instead of inventing fake names.
			if (m_isChatModel && !configuredPremise.empty() && needPremiseCharacterExtract && !m_cancel.load())
			{
				extractRivalsFromPremiseWithGrammar(configuredPremise);
			}

			// Setup step A2: for custom unmatched premises ("neutral"), infer tone, place, and 6 concrete
			// 2-word prop/action nouns via GBNF so moves sound native to the exact premise.
			if (m_isChatModel && !configuredPremise.empty() && m_genreId == "neutral" && !m_cancel.load())
			{
				generateCustomAssetSheet(configuredPremise);
			}

			// Setup step B: for random genre matches, optionally invent fresh rival names with GBNF
			// strictly enforcing "Name1 vs Name2" (no regex guesswork).
			if (m_isChatModel && configuredPremise.empty() && !m_cancel.load())
			{
				generateRivalNamesWithGrammar();
			}

			if (m_cancel.load())
				return;

			// Opening sentence tailored to the actual premise and tone (starts with direct character presence)
			std::string cleanSetting = trimTrailingSentencePunct(m_setting);
			std::string introUser =
				"Write ONE vivid opening sentence starting this scene directly between " + m_whiteLeader + " and " +
				m_blackLeader + " (" + cleanSetting + "). Tone: " + m_tone +
				". Begin straight with one of the characters acting or noticing a concrete detail, naming both.";
			m_introUserPrompt = introUser;

			std::string openingPrompt;
			if (m_isChatModel)
			{
				std::vector<ChatMessage> msgs;
				msgs.push_back({"system", buildSystemPrompt()});
				msgs.push_back({"user", introUser});
				openingPrompt = applyChatTemplate(msgs);
			}
			else
			{
				openingPrompt =
					m_whiteLeader + " and " + m_blackLeader + " stood face to face across the " + m_setting + " as ";
			}

			std::string cleanIntro;
			const float temps[] = {0.72f, 0.82f};
			float bestScore = -1.0f;
			for (int attempt = 0; attempt < 2 && !m_cancel.load(); ++attempt)
			{
				std::string raw = generateText(openingPrompt, 80, 1, temps[attempt], nullptr, false);
				if (m_cancel.load())
					return;
				std::string candidate =
					cleanNarrativeText(m_isChatModel ? raw : (openingPrompt + raw), m_whiteLeader, m_blackLeader, 1);
				auto vr = NarratorText::validateNarrative(candidate, {}, m_whiteLeader, m_blackLeader, "", m_setting,
														  true, false);
				if (!vr.hardFail && vr.score > bestScore)
				{
					bestScore = vr.score;
					cleanIntro = candidate;
				}
				if (vr.ok)
					break;
			}

			if (m_cancel.load())
				return;

			std::string fullIntro;
			if (!configuredPremise.empty())
			{
				fullIntro = (!cleanIntro.empty() && cleanIntro.size() >= 20)
								? cleanIntro
								: ensureSentenceTerminated(configuredPremise);
			}
			else if (!cleanIntro.empty() && cleanIntro.size() >= 16)
			{
				fullIntro = cleanIntro;
			}
			else
			{
				fullIntro = m_whiteLeader + " and " + m_blackLeader + " stood across the " + m_setting +
							", each waiting for the first move.";
			}

			setActivePremise(fullIntro);
			out.append(sanitizeForEngine(fullIntro));
			out.setStatus(StoryStatus::Idle);

			WeirdEngine::Logger::log("==================== [Story Opening Premise] ====================");
			WeirdEngine::Logger::log("[Genre Pack] " + m_genreLabel + " (" + m_genreId +
									 ") | Rivals: " + m_whiteLeader + " vs " + m_blackLeader);
			WeirdEngine::Logger::log("[Assets] P=" + m_assets.pawn + ", N=" + m_assets.knight +
									 ", B=" + m_assets.bishop + ", R=" + m_assets.rook + ", Q=" + m_assets.queen +
									 ", K=" + m_assets.king);
			WeirdEngine::Logger::log("[Story Intro Output] " + fullIntro);
			logDatasetEntry(0, 0, "", "", "", "", "", "", "Opening confrontation", fullIntro, openingPrompt, fullIntro);
		}

		void narrate(const MoveAnnotation& annotation, StoryStream& out) override
		{
			if (!isLoaded() || m_cancel.load())
				return;

			m_stateTracker.recordMove(annotation, m_whiteLeader, m_blackLeader, m_assets);
			m_pendingMoves.push_back(annotation);

			const bool isCheckmate =
				annotation.tactics.checkmate || (annotation.gameEnded && annotation.gameState == GameState::Checkmate);
			const bool isStalemate =
				annotation.tactics.stalemate || (annotation.gameEnded && annotation.gameState == GameState::Stalemate);
			const bool isGameOver = isCheckmate || isStalemate || annotation.tactics.draw || annotation.gameEnded;
			const bool immediate = StoryWorld::isImmediateFlushMove(annotation);

			bool batchHasNotable = false;
			for (const auto& m : m_pendingMoves)
			{
				if (StoryWorld::isNotableMove(m))
				{
					batchHasNotable = true;
					break;
				}
			}

			// Smart cadence:
			//   - Game over / blunder / brilliant / check / promotion / queen capture / big swing: flush immediately
			//   - Move 1 completion (Black replies): flush immediately so player sees instant story feedback
			//   - Any full turn (Black moved) with a capture/tactic/castling/mistake: flush immediately
			//   - Consecutive quiet turns: batch up to 2 full turns (4 half-moves) when quiet batching is enabled
			bool shouldFlush = false;
			if (isGameOver || immediate)
			{
				shouldFlush = true;
			}
			else if (annotation.mover == Color::Black)
			{
				if (!m_enableQuietBatching || m_turnIndex == 0 || batchHasNotable || m_pendingMoves.size() >= 4)
					shouldFlush = true;
			}
			else if (m_pendingMoves.size() >= 4)
			{
				shouldFlush = true;
			}

			if (!shouldFlush)
				return;

			std::vector<MoveAnnotation> batch = std::move(m_pendingMoves);
			m_pendingMoves.clear();

			m_turnIndex++;
			out.setStatus(StoryStatus::Generating);

			// Determine metadata for dataset logging
			std::string whiteSan, whiteQuality, whiteEval;
			std::string blackSan, blackQuality, blackEval;
			for (const auto& m : batch)
			{
				if (m.mover == Color::White)
				{
					whiteSan = m.san.empty() ? "?" : m.san;
					whiteQuality = qualityName(m.quality);
					whiteEval = AnnotationWriter::formatScore(m.evalAfterCp);
				}
				else
				{
					blackSan = m.san.empty() ? "?" : m.san;
					blackQuality = qualityName(m.quality);
					blackEval = AnnotationWriter::formatScore(m.evalAfterCp);
				}
			}

			const std::string dramaticEvent =
				StoryWorld::formatBatchConflict(batch, m_whiteLeader, m_blackLeader, m_assets);

			bool hasBigEvent = isGameOver || immediate;
			if (!hasBigEvent)
			{
				for (const auto& m : batch)
				{
					if (m.hasCapture || m.tactics.fork || m.tactics.pin || m.tactics.skewer ||
						m.tactics.discoveredAttack || m.quality == MoveQuality::Mistake ||
						m.quality == MoveQuality::Miss)
					{
						hasBigEvent = true;
						break;
					}
				}
			}

			const int maxSentences = isGameOver ? 2 : (hasBigEvent ? 2 : 1);
			const int maxTokens = isGameOver ? 120 : (hasBigEvent ? 100 : 75);

			std::string userTurnBody;
			std::string contextPrompt;
			if (isGameOver)
			{
				contextPrompt = buildEpiloguePrompt(dramaticEvent, maxTokens, annotation, &userTurnBody);
			}
			else
			{
				contextPrompt = buildContextPrompt(dramaticEvent, maxTokens, annotation, hasBigEvent, &userTurnBody);
			}

			// Determine required actor grounding for validation
			bool hasWhiteMove = false;
			bool hasBlackMove = false;
			for (const auto& m : batch)
			{
				if (m.mover == Color::White)
					hasWhiteMove = true;
				else
					hasBlackMove = true;
			}
			std::string requiredActor;
			if (hasWhiteMove && !hasBlackMove)
				requiredActor = m_whiteLeader;
			else if (hasBlackMove && !hasWhiteMove)
				requiredActor = m_blackLeader;
			else if (isCheckmate)
				requiredActor = (annotation.mover == Color::White) ? m_whiteLeader : m_blackLeader;

			WeirdEngine::Logger::log("-------------------- [Story Turn #" + std::to_string(m_turnIndex) + " (Move " +
									 std::to_string(annotation.fullMoveNumber) + ", " + std::to_string(batch.size()) +
									 " ply)] --------------------");
			for (const auto& m : batch)
				WeirdEngine::Logger::log("[Chess Input] " + formatMoveLog(m));
			WeirdEngine::Logger::log("[Action Translation]\n" + dramaticEvent);

			// Generate with validation & retry (up to 3 attempts) to prevent context poisoning.
			const float retryTemps[] = {0.70f, 0.80f, 0.56f};
			std::string bestCandidate;
			float bestScore = -1.0f;
			std::string lastReason;

			for (int attempt = 0; attempt < 3 && !m_cancel.load(); ++attempt)
			{
				std::string raw =
					generateText(contextPrompt, maxTokens, maxSentences, retryTemps[attempt], nullptr, true);
				if (m_cancel.load())
					return;

				std::string candidate = cleanNarrativeText(raw, m_whiteLeader, m_blackLeader, maxSentences);
				auto vr = NarratorText::validateNarrative(candidate, m_storyHistory, m_whiteLeader, m_blackLeader,
														  requiredActor, m_setting,
														  (hasWhiteMove && hasBlackMove && !isGameOver), isGameOver);
				lastReason = vr.reason;
				if (!vr.hardFail && vr.score > bestScore)
				{
					bestScore = vr.score;
					bestCandidate = candidate;
				}
				if (vr.ok)
				{
					if (attempt > 0)
					{
						WeirdEngine::Logger::log("[LlamaNarrator] Accepted retry #" + std::to_string(attempt) +
												 " (score=" + std::to_string(vr.score) + ")");
					}
					break;
				}
			}

			if (m_cancel.load())
				return;

			std::string finalBeat;
			bool usedFallback = false;
			if (!bestCandidate.empty() && bestScore >= 0.45f)
			{
				finalBeat = bestCandidate;
			}
			else
			{
				usedFallback = true;
				finalBeat =
					cleanNarrativeText(StoryWorld::formatFallbackProse(batch, m_whiteLeader, m_blackLeader, m_assets),
									   m_whiteLeader, m_blackLeader, maxSentences);
				WeirdEngine::Logger::warning("[LlamaNarrator] Used fallback prose (reason=" + lastReason + ")");
			}

			if (!finalBeat.empty())
			{
				std::string fullContext = m_activePremise;
				for (const auto& beat : m_storyHistory)
					fullContext += " " + beat;

				m_storyHistory.push_back(finalBeat);
				m_turnHistory.push_back({userTurnBody, finalBeat});
				out.append(sanitizeForEngine(finalBeat));

				WeirdEngine::Logger::log("[LLM Story Output #" + std::to_string(m_turnIndex) +
										 (usedFallback ? " (Fallback)] " : "] ") + finalBeat);
				logDatasetEntry(m_turnIndex, annotation.fullMoveNumber, whiteSan, whiteQuality, whiteEval, blackSan,
								blackQuality, blackEval, dramaticEvent, fullContext, contextPrompt, finalBeat);
			}

			// Update story status on game end
			if (isCheckmate)
			{
				out.setStatus(StoryStatus::EndedAbruptly);
				logMatchSummary("Checkmate victory");
			}
			else if (isStalemate)
			{
				if (annotation.winChanceBefore >= 0.65f || annotation.impact == ImpactLevel::Critical)
				{
					out.setStatus(StoryStatus::EndedAbruptly);
					logMatchSummary("Stalemate throw");
				}
				else
				{
					out.setStatus(StoryStatus::EndedNaturally);
					logMatchSummary("Stalemate draw");
				}
			}
			else if (isGameOver)
			{
				out.setStatus(StoryStatus::EndedNaturally);
				logMatchSummary("Game drawn");
			}
			else
			{
				out.setStatus(StoryStatus::Generating);
			}
		}

		// ---- Public test & inspection hooks ----
		std::string testBuildContextPrompt(const std::string& dramaticEvent, int maxTokens, const MoveAnnotation& ann)
		{
			return buildContextPrompt(dramaticEvent, maxTokens, ann, StoryWorld::isNotableMove(ann), nullptr);
		}

		std::string testBuildEpiloguePrompt(const std::string& dramaticEvent, int maxTokens, const MoveAnnotation& ann)
		{
			return buildEpiloguePrompt(dramaticEvent, maxTokens, ann, nullptr);
		}

		void addStoryBeat(const std::string& beat)
		{
			m_storyHistory.push_back(beat);
			m_turnHistory.push_back({"Events:\n- Continue the scene.", beat});
		}

		void setActivePremise(const std::string& premise)
		{
			std::lock_guard<std::mutex> lock(m_configMutex);
			m_activePremise = premise;
			if (m_introUserPrompt.empty())
			{
				m_introUserPrompt = "Write ONE calm opening sentence establishing the standoff between " +
									m_whiteLeader + " and " + m_blackLeader + ".";
			}
		}

		void setLeaders(const std::string& white, const std::string& black)
		{
			m_whiteLeader = white;
			m_blackLeader = black;
		}

		bool setGenrePackById(const std::string& id)
		{
			const GenrePack* p = StoryWorld::findGenrePackById(id);
			if (!p)
				return false;
			m_genreId = p->id;
			m_genreLabel = p->label;
			m_setting = p->setting;
			m_tone = p->tone;
			m_assets = p->assets;
			return true;
		}

		std::string getActiveGenreId() const
		{
			return m_genreId;
		}

		const PieceAssets& getActiveAssets() const
		{
			return m_assets;
		}

		const std::string& getWhiteLeader() const
		{
			return m_whiteLeader;
		}

		const std::string& getBlackLeader() const
		{
			return m_blackLeader;
		}

		static std::string testDescribePieceAction(const MoveAnnotation& ann, const std::string& moverName,
												   const std::string& enemyName,
												   const PieceAssets& assets = PieceAssets{})
		{
			return StoryWorld::describeMoveEvent(ann, moverName, enemyName, assets);
		}

	private:
		struct ChatMessage
		{
			std::string role;
			std::string content;
		};

		struct TurnRecord
		{
			std::string userBody;
			std::string assistantBeat;
		};

		static void quietLlamaLog(ggml_log_level level, const char* text, void* user_data)
		{
			(void)user_data;
			if (level == GGML_LOG_LEVEL_ERROR && text)
			{
				WeirdEngine::Logger::error(std::string("[llama.cpp] ") + text);
			}
		}

		static std::string trimTrailingSentencePunct(std::string s)
		{
			NarratorText::collapseWhitespace(s);
			while (!s.empty() && (s.back() == '.' || s.back() == ' '))
				s.pop_back();
			return s;
		}

		static std::string ensureSentenceTerminated(std::string s)
		{
			NarratorText::collapseWhitespace(s);
			if (s.empty())
				return s;
			if (s[0] >= 'a' && s[0] <= 'z')
				s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
			char b = s.back();
			if (b != '.' && b != '!' && b != '?' && b != '"')
				s += '.';
			return s;
		}

		void reseedRng()
		{
			std::lock_guard<std::mutex> lock(m_configMutex);
			reseedRngLocked();
		}

		void reseedRngLocked()
		{
			if (m_configuredSeed >= 0)
			{
				m_rng.seed(static_cast<uint64_t>(m_configuredSeed));
			}
			else
			{
				std::random_device rd;
				uint64_t t =
					static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
				m_rng.seed(t ^ (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()));
			}
		}

		uint32_t nextSamplerSeed()
		{
			return static_cast<uint32_t>(m_rng() & 0xFFFFFFFFu);
		}

		// Tokenizes with explicit `parseSpecial` flag and guards against double-BOS
		// when chat templates (like Gemma 4 / Llama 3) emit BOS explicitly.
		std::vector<llama_token> tokenizeText(const std::string& text, bool addSpecial, bool parseSpecial) const
		{
			if (!m_vocab || text.empty())
				return {};

			bool effectiveAddSpecial = addSpecial;
			llama_token bos = llama_vocab_bos(m_vocab);
			if (effectiveAddSpecial && parseSpecial && bos != LLAMA_TOKEN_NULL)
			{
				char bosBuf[64];
				int nBos = llama_token_to_piece(m_vocab, bos, bosBuf, sizeof(bosBuf), 0, true);
				if (nBos > 0 && text.size() >= static_cast<size_t>(nBos) &&
					text.compare(0, static_cast<size_t>(nBos), bosBuf, static_cast<size_t>(nBos)) == 0)
				{
					effectiveAddSpecial = false;
				}
			}

			std::vector<llama_token> tokens(text.size() + 16);
			int32_t n = llama_tokenize(m_vocab, text.c_str(), static_cast<int32_t>(text.size()), tokens.data(),
									   static_cast<int32_t>(tokens.size()), effectiveAddSpecial, parseSpecial);
			if (n < 0)
			{
				tokens.resize(static_cast<size_t>(-n));
				n = llama_tokenize(m_vocab, text.c_str(), static_cast<int32_t>(text.size()), tokens.data(),
								   static_cast<int32_t>(tokens.size()), effectiveAddSpecial, parseSpecial);
			}
			if (n <= 0)
				return {};
			tokens.resize(static_cast<size_t>(n));

			// Dedup leading BOS if template string + model flag both added one.
			if (bos != LLAMA_TOKEN_NULL && tokens.size() >= 2 && tokens[0] == bos && tokens[1] == bos)
				tokens.erase(tokens.begin());

			return tokens;
		}

		int countTokens(const std::string& text, bool parseSpecial = false) const
		{
			return static_cast<int>(tokenizeText(text, false, parseSpecial).size());
		}

		// Collects single-token IDs for unmistakable board-game terms and markdown symbols
		// so prose sampling suppresses them at zero prompt-token cost.
		void buildBannedTokenBiases()
		{
			m_proseLogitBiases.clear();
			if (!m_vocab)
				return;

			static const std::vector<std::string> baseWords = {
				"chess",	 "chessboard", "checkerboard", "pawn",		"pawns",	"rook",
				"rooks",	 "checkmate",  "checkmated",   "stalemate", "castling", "grandmaster",
				"stockfish", "centipawn",  "zugzwang",	   "fianchetto"};
			static const std::vector<std::string> rawSymbols = {
				"**",  "```", "`",	"#",  "###",		  "##",
				" *",  "*",	  "'",	"'s", "'t",			  "'re",
				"'ll", "'ve", "'d", "'m", "\xE2\x80\x99", "\xE2\x80\x99s",
				" |",  "|"};

			std::set<llama_token> banned;
			auto addIfSingleToken = [&](const std::string& s)
			{
				auto toks = tokenizeText(s, false, false);
				if (toks.size() == 1 && !llama_vocab_is_eog(m_vocab, toks[0]) &&
					!llama_vocab_is_control(m_vocab, toks[0]))
				{
					banned.insert(toks[0]);
				}
			};

			for (const auto& w : baseWords)
			{
				std::string cap = w;
				cap[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(cap[0])));
				addIfSingleToken(w);
				addIfSingleToken(" " + w);
				addIfSingleToken(cap);
				addIfSingleToken(" " + cap);
			}
			for (const auto& sym : rawSymbols)
			{
				addIfSingleToken(sym);
			}

			// Scan vocabulary once so models cannot route around single-token bans via escapes (e.g. \\' or smart
			// quotes).
			const int32_t nVocab = llama_vocab_n_tokens(m_vocab);
			char tokBuf[128];
			for (llama_token t = 0; t < nVocab; ++t)
			{
				if (llama_vocab_is_eog(m_vocab, t) || llama_vocab_is_control(m_vocab, t))
					continue;
				int len = llama_token_to_piece(m_vocab, t, tokBuf, sizeof(tokBuf), 0, false);
				if (len <= 0)
					continue;
				std::string_view sv(tokBuf, static_cast<size_t>(len));
				if (sv.find('\'') != std::string_view::npos || sv.find('\\') != std::string_view::npos ||
					sv.find('`') != std::string_view::npos || sv.find('#') != std::string_view::npos ||
					sv.find('*') != std::string_view::npos || sv.find("\xE2\x80\x98") != std::string_view::npos ||
					sv.find("\xE2\x80\x99") != std::string_view::npos)
				{
					banned.insert(t);
				}
			}

			m_proseLogitBiases.reserve(banned.size());
			for (llama_token tok : banned)
			{
				m_proseLogitBiases.push_back(llama_logit_bias{tok, -std::numeric_limits<float>::infinity()});
			}
		}

		static std::vector<ChatMessage> foldSystemIntoFirstUser(const std::vector<ChatMessage>& msgs)
		{
			std::string sys;
			std::vector<ChatMessage> out;
			for (const auto& m : msgs)
			{
				if (m.role == "system")
				{
					if (!sys.empty())
						sys += "\n\n";
					sys += m.content;
				}
				else
				{
					out.push_back(m);
				}
			}
			if (!sys.empty())
			{
				if (!out.empty() && out.front().role == "user")
					out.front().content = sys + "\n\n" + out.front().content;
				else
					out.insert(out.begin(), {"user", sys});
			}
			return out;
		}

		// Formats multi-turn messages using the model's exact Jinja template (with
		// thinking disabled), falling back cleanly to model-family formatting if
		// llama-common is unavailable (e.g. WebAssembly build) or throws.
		std::string applyChatTemplate(const std::vector<ChatMessage>& messages) const
		{
#ifdef WEIRDCHESS_HAS_LLAMA_COMMON
			if (m_chatTemplates)
			{
				auto tryApply = [&](const std::vector<ChatMessage>& seq) -> std::optional<std::string>
				{
					try
					{
						common_chat_templates_inputs inputs;
						inputs.use_jinja = true;
						inputs.add_generation_prompt = true;
						inputs.enable_thinking = false;
						inputs.reasoning_format = COMMON_REASONING_FORMAT_NONE;
						inputs.messages.reserve(seq.size());
						for (const auto& m : seq)
						{
							common_chat_msg cm;
							cm.role = m.role;
							cm.content = m.content;
							inputs.messages.push_back(std::move(cm));
						}
						common_chat_params params = common_chat_templates_apply(m_chatTemplates.get(), inputs);
						if (!params.prompt.empty())
							return params.prompt;
					}
					catch (const std::exception&)
					{
						return std::nullopt;
					}
					return std::nullopt;
				};

				if (auto res = tryApply(messages))
					return *res;

				// Retry with system message folded into first user turn (e.g. Gemma 2 templates).
				if (auto res = tryApply(foldSystemIntoFirstUser(messages)))
					return *res;
			}
#endif

			// Explicit Gemma 4 (<|turn>/<turn|>) fallback before heuristic llama_chat_apply_template
			if (m_rawChatTemplate.find("<|turn>") != std::string::npos ||
				NarratorText::toLower(m_loadedPath).find("gemma-4") != std::string::npos ||
				NarratorText::toLower(m_loadedPath).find("gemma4") != std::string::npos)
			{
				std::string s;
				for (const auto& m : messages)
				{
					std::string role = (m.role == "assistant") ? "model" : m.role;
					s += "<|turn>" + role + "\n" + m.content + "<turn|>\n";
				}
				s += "<|turn>model\n";
				return s;
			}

			// Try llama.cpp built-in heuristic template matcher
			if (!m_rawChatTemplate.empty())
			{
				auto tryHeuristic = [&](const std::vector<ChatMessage>& seq) -> std::optional<std::string>
				{
					std::vector<llama_chat_message> cmsgs;
					cmsgs.reserve(seq.size());
					for (const auto& m : seq)
						cmsgs.push_back({m.role.c_str(), m.content.c_str()});
					int32_t needed = llama_chat_apply_template(m_rawChatTemplate.c_str(), cmsgs.data(), cmsgs.size(),
															   true, nullptr, 0);
					if (needed <= 0)
						return std::nullopt;
					std::string buf(static_cast<size_t>(needed + 1), '\0');
					int32_t written = llama_chat_apply_template(m_rawChatTemplate.c_str(), cmsgs.data(), cmsgs.size(),
																true, buf.data(), static_cast<int32_t>(buf.size()));
					if (written <= 0)
						return std::nullopt;
					buf.resize(static_cast<size_t>(written));
					return buf;
				};

				if (auto res = tryHeuristic(messages))
					return *res;
				if (auto res = tryHeuristic(foldSystemIntoFirstUser(messages)))
					return *res;
			}

			// Model-family explicit fallback (no manual BOS — tokenizeText adds BOS if needed)
			std::string lowerPath = NarratorText::toLower(m_loadedPath);
			if (m_rawChatTemplate.find("<start_of_turn>") != std::string::npos ||
				lowerPath.find("gemma") != std::string::npos)
			{
				auto folded = foldSystemIntoFirstUser(messages);
				std::string s;
				for (const auto& m : folded)
				{
					std::string role = (m.role == "assistant") ? "model" : m.role;
					s += "<start_of_turn>" + role + "\n" + m.content + "<end_of_turn>\n";
				}
				s += "<start_of_turn>model\n";
				return s;
			}
			if (m_rawChatTemplate.find("<|start_header_id|>") != std::string::npos ||
				lowerPath.find("llama-3") != std::string::npos)
			{
				std::string s;
				for (const auto& m : messages)
				{
					s += "<|start_header_id|>" + m.role + "<|end_header_id|>\n\n" + m.content + "<|eot_id|>";
				}
				s += "<|start_header_id|>assistant<|end_header_id|>\n\n";
				return s;
			}

			// ChatML fallback (Qwen, SmolLM, etc.)
			std::string s;
			for (const auto& m : messages)
			{
				s += "<|im_start|>" + m.role + "\n" + m.content + "<|im_end|>\n";
			}
			s += "<|im_start|>assistant\n";
			return s;
		}

		// Concise, positive system prompt — byte-identical every turn for KV-cache reuse.
		std::string buildSystemPrompt() const
		{
			std::string kind = (m_genreId == "neutral") ? "encounter and clash" : "rivalry";
			std::string cleanSetting = trimTrailingSentencePunct(m_setting);
			return "You are a vivid fiction narrator telling the " + kind + " between " + m_whiteLeader + " and " +
				   m_blackLeader + ".\nPremise: " + cleanSetting + ".\nTone: " + m_tone +
				   ".\nRules:\n"
				   "1. Turn the structured event notes into fresh, vivid story prose (never copy tags or labels).\n"
				   "2. Follow every event and actor faithfully; spotlight [KEY] lines and match the Style cue length.\n"
				   "3. Match intensity to the Phase and Balance line (calm openings, fierce crises).\n"
				   "4. Use concrete details from the live setting and full uncontracted words (avoid apostrophes).";
		}

		std::string buildContextPrompt(const std::string& dramaticEvent, int maxTokens, const MoveAnnotation& ann,
									   bool hasBigEvent, std::string* outUserBody) const
		{
			const std::string stateCard =
				m_stateTracker.formatStateCard(ann, m_whiteLeader, m_blackLeader, m_assets, m_genreId == "neutral");
			const bool isOpening = (StoryWorld::simplePhase(ann) == 0);
			const std::string focus = StoryWorld::pickBeatFocus(m_turnIndex, hasBigEvent, isOpening);

			std::string userBody = stateCard + "\nEvents:\n" + dramaticEvent + "\nStyle cue: " + focus;
			if (outUserBody)
				*outUserBody = userBody;

			if (!m_isChatModel)
			{
				std::string prompt = "In the " + m_setting + ": " + m_activePremise + " ";
				size_t keep = std::min<size_t>(3, m_storyHistory.size());
				for (size_t i = m_storyHistory.size() - keep; i < m_storyHistory.size(); ++i)
					prompt += m_storyHistory[i] + " ";
				prompt += "Next, ";
				return prompt;
			}

			const int maxCtxBudget =
				std::min<int>(static_cast<int>(m_ctxCapacity), ChessConfig::STORY_MAX_CONTEXT_TOKENS);
			const int maxBeats = ChessConfig::STORY_MAX_HISTORY_BEATS;

			// Build fixed prefix (system + 2 neutral few-shot demos + opening premise turn)
			std::vector<ChatMessage> prefixMsgs;
			prefixMsgs.push_back({"system", buildSystemPrompt()});
			for (const auto& ex : StoryWorld::neutralFewShotExamples())
			{
				prefixMsgs.push_back({"user", ex.user});
				prefixMsgs.push_back({"assistant", ex.assistant});
			}
			if (!m_activePremise.empty())
			{
				std::string introReq =
					m_introUserPrompt.empty()
						? ("Begin the live story for " + m_whiteLeader + " vs " + m_blackLeader + " in: " + m_setting)
						: m_introUserPrompt;
				prefixMsgs.push_back({"user", introReq});
				prefixMsgs.push_back({"assistant", m_activePremise});
			}

			int usedTokens = countTokens(userBody) + maxTokens + 120;
			for (const auto& pm : prefixMsgs)
				usedTokens += countTokens(pm.content) + 10;

			// Select up to STORY_MAX_HISTORY_BEATS most recent multi-turn pairs within budget.
			std::vector<const TurnRecord*> chosen;
			for (auto it = m_turnHistory.rbegin(); it != m_turnHistory.rend(); ++it)
			{
				if (static_cast<int>(chosen.size()) >= maxBeats)
					break;
				int pairToks = countTokens(it->userBody) + countTokens(it->assistantBeat) + 20;
				if (usedTokens + pairToks > maxCtxBudget)
					break;
				usedTokens += pairToks;
				chosen.push_back(&(*it));
			}
			std::reverse(chosen.begin(), chosen.end());

			std::vector<ChatMessage> fullMsgs = std::move(prefixMsgs);
			for (const TurnRecord* tr : chosen)
			{
				fullMsgs.push_back({"user", tr->userBody});
				fullMsgs.push_back({"assistant", tr->assistantBeat});
			}
			fullMsgs.push_back({"user", userBody});

			return applyChatTemplate(fullMsgs);
		}

		std::string buildEpiloguePrompt(const std::string& dramaticEvent, int maxTokens, const MoveAnnotation& ann,
										std::string* outUserBody) const
		{
			const std::string& actor = (ann.mover == Color::White) ? m_whiteLeader : m_blackLeader;
			const std::string& other = (ann.mover == Color::White) ? m_blackLeader : m_whiteLeader;

			std::string outcomeStr;
			if (ann.tactics.checkmate || ann.gameState == GameState::Checkmate)
			{
				outcomeStr = actor + " has delivered the decisive finishing blow and won outright over " + other + ".";
			}
			else if (ann.tactics.stalemate || ann.gameState == GameState::Stalemate)
			{
				if (ann.winChanceBefore >= 0.65f || ann.impact == ImpactLevel::Critical)
				{
					outcomeStr = actor + " held the winning upper hand, yet accidentally locked " + other +
								 " into a total deadlock, ending in a bitter unresolved tie.";
				}
				else
				{
					outcomeStr = "The contest froze into a sudden stalemate, leaving neither " + m_whiteLeader +
								 " nor " + m_blackLeader + " able to move forward.";
				}
			}
			else if (ann.gameState == GameState::InsufficientMaterial || ann.gameState == GameState::FiftyMoveRule ||
					 ann.gameState == GameState::ThreefoldRepetition || ann.tactics.draw)
			{
				outcomeStr = "The clash ended in a hard-fought draw with no victor.";
			}
			else
			{
				outcomeStr = other + " yielded, leaving " + actor + " victorious.";
			}

			const std::string stateCard =
				m_stateTracker.formatStateCard(ann, m_whiteLeader, m_blackLeader, m_assets, m_genreId == "neutral");

			std::string userBody = stateCard + "\nFinal outcome: " + outcomeStr + "\nFinal event:\n" + dramaticEvent +
								   "\nStyle cue: Write 2 vivid concluding sentences giving clear thematic closure in "
								   "this setting.";
			if (outUserBody)
				*outUserBody = userBody;

			if (!m_isChatModel)
			{
				return m_activePremise + " " + outcomeStr + " In the final moment, ";
			}

			const int maxCtxBudget =
				std::min<int>(static_cast<int>(m_ctxCapacity), ChessConfig::STORY_MAX_CONTEXT_TOKENS);
			const int maxBeats = ChessConfig::STORY_MAX_HISTORY_BEATS;

			std::vector<ChatMessage> fullMsgs;
			fullMsgs.push_back({"system", buildSystemPrompt()});
			if (!m_activePremise.empty())
			{
				fullMsgs.push_back({"user", "Opening scene of " + m_whiteLeader + " vs " + m_blackLeader + "."});
				fullMsgs.push_back({"assistant", m_activePremise});
			}

			int usedTokens = countTokens(userBody) + maxTokens + 140;
			for (const auto& m : fullMsgs)
				usedTokens += countTokens(m.content) + 10;

			std::vector<const TurnRecord*> chosen;
			for (auto it = m_turnHistory.rbegin(); it != m_turnHistory.rend(); ++it)
			{
				if (static_cast<int>(chosen.size()) >= maxBeats)
					break;
				int pairToks = countTokens(it->userBody) + countTokens(it->assistantBeat) + 20;
				if (usedTokens + pairToks > maxCtxBudget)
					break;
				usedTokens += pairToks;
				chosen.push_back(&(*it));
			}
			std::reverse(chosen.begin(), chosen.end());
			for (const TurnRecord* tr : chosen)
			{
				fullMsgs.push_back({"user", tr->userBody});
				fullMsgs.push_back({"assistant", tr->assistantBeat});
			}
			fullMsgs.push_back({"user", userBody});

			return applyChatTemplate(fullMsgs);
		}

		// Generates "Name1 vs Name2" constrained by a GBNF grammar (zero regex hacks).
		void generateRivalNamesWithGrammar()
		{
			static const char* kRivalGrammar = "root ::= name \" vs \" name\n"
											   "name ::= word (\" \" word)?\n"
											   "word ::= [A-Z][a-z]{2,12}\n";

			std::vector<ChatMessage> msgs = {
				{"system",
				 "Invent two distinct, memorable rival names fitting the setting. Format strictly as: NameOne vs "
				 "NameTwo."},
				{"user", "Setting: clockmakers workshop\nExample: Master Bram vs Apprentice Vera\n\nSetting: " +
							 m_setting + "\nRivals:"}};
			std::string prompt = applyChatTemplate(msgs);
			std::string raw = generateText(prompt, 20, 0, 0.45f, kRivalGrammar, false);
			if (m_cancel.load() || raw.empty())
				return;

			size_t sep = raw.find(" vs ");
			if (sep == std::string::npos)
				return;
			std::string n1 = raw.substr(0, sep);
			std::string n2 = raw.substr(sep + 4);
			NarratorText::collapseWhitespace(n1);
			NarratorText::collapseWhitespace(n2);
			if (n1.size() >= 3 && n2.size() >= 3 && n1.size() <= 26 && n2.size() <= 26 &&
				NarratorText::toLower(n1) != NarratorText::toLower(n2) &&
				!NarratorText::containsChessJargon(n1, m_setting) && !NarratorText::containsChessJargon(n2, m_setting))
			{
				// Guard against echoing the few-shot example names
				std::string l1 = NarratorText::toLower(n1);
				std::string l2 = NarratorText::toLower(n2);
				if (l1.find("bram") == std::string::npos && l2.find("vera") == std::string::npos)
				{
					m_whiteLeader = n1;
					m_blackLeader = n2;
				}
			}
		}

		// Extracts the two main characters from a free-form custom premise via GBNF
		// (e.g. "Bart Simpson was meeting Skrillex for the first time." -> "Bart Simpson vs Skrillex").
		// If only one character appears in the premise, the model pairs them with a fitting counterpart.
		void extractRivalsFromPremiseWithGrammar(const std::string& premise)
		{
			static const char* kExtractGrammar = "root ::= name \" vs \" name\n"
												 "name ::= nword (\" \" nword)? (\" \" nword)?\n"
												 "nword ::= [A-Z0-9][a-zA-Z0-9-]*\n";

			std::vector<ChatMessage> msgs = {
				{"system",
				 "Extract the two main characters from the user premise using their exact names (if only one is named, "
				 "invent a fitting counterpart). Output ONLY: NameOne vs NameTwo"},
				{"user", "SpongeBob accidentally walks into Gordon Ramsay in a diner."},
				{"assistant", "SpongeBob vs Gordon Ramsay"},
				{"user", "Sherlock Holmes encounters Dracula inside a foggy library."},
				{"assistant", "Sherlock Holmes vs Dracula"},
				{"user", trimTrailingSentencePunct(premise) + "."}};
			std::string prompt = applyChatTemplate(msgs);
			std::string raw = generateText(prompt, 24, 0, 0.10f, kExtractGrammar, false);
			WeirdEngine::Logger::log("[LlamaNarrator] Premise character extract raw: '" + raw + "'");
			if (m_cancel.load() || raw.empty())
				return;

			size_t sep = raw.find(" vs ");
			if (sep == std::string::npos)
				return;
			std::string n1 = raw.substr(0, sep);
			std::string n2 = raw.substr(sep + 4);
			NarratorText::collapseWhitespace(n1);
			NarratorText::collapseWhitespace(n2);

			std::string l1 = NarratorText::toLower(n1);
			std::string l2 = NarratorText::toLower(n2);
			std::string lPrem = NarratorText::toLower(premise);
			bool copiedDemo =
				((l1.find("spongebob") != std::string::npos && lPrem.find("spongebob") == std::string::npos) ||
				 (l2.find("ramsay") != std::string::npos && lPrem.find("ramsay") == std::string::npos) ||
				 (l1.find("sherlock") != std::string::npos && lPrem.find("sherlock") == std::string::npos) ||
				 (l2.find("dracula") != std::string::npos && lPrem.find("dracula") == std::string::npos));
			if (!copiedDemo && n1.size() >= 2 && n2.size() >= 2 && n1.size() <= 30 && n2.size() <= 30 && l1 != l2 &&
				!NarratorText::containsChessJargon(n1, premise) && !NarratorText::containsChessJargon(n2, premise))
			{
				m_whiteLeader = n1;
				m_blackLeader = n2;
			}
		}

		// Generates tone, concrete place, and 6 two-word concrete prop/action nouns for custom
		// unmatched premises via GBNF so moves sound vivid and native to the user's exact premise.
		void generateCustomAssetSheet(const std::string& premise)
		{
			static const char* kAssetGrammar =
				"root ::= \"TONE: \" tone \"\\nPLACE: \" place \"\\nSMALL: \" pair \"\\nTRICK: \" pair "
				"\"\\nANGLE: \" pair \"\\nHEAVY: \" pair \"\\nACE: \" pair \"\\nPRIZE: \" pair\n"
				"tone ::= word \", \" word \", \" word\n"
				"place ::= word \" \" word (\" \" word)? (\" \" word)? (\" \" word)?\n"
				"pair ::= word \" \" word\n"
				"word ::= [a-z][a-z-]{1,12}\n";

			std::vector<ChatMessage> msgs = {
				{"system",
				 "Design a story bible for a two-character encounter. Pick the matching TONE (3 adjectives), a "
				 "concrete "
				 "PLACE (2-5 lowercase words), and 6 concrete two-word physical props, gestures, or signature tricks "
				 "(adjective+noun or noun+noun) fitting these exact characters."},
				{"user", "Premise: SpongeBob meets Gordon Ramsay in a late-night diner. Characters: SpongeBob vs "
						 "Gordon Ramsay.\n"
						 "TONE: comedic, chaotic, lively\n"
						 "PLACE: neon greasy-spoon diner counter\n"
						 "SMALL: spatula flip\n"
						 "TRICK: cheeky joke\n"
						 "ANGLE: sharp glare\n"
						 "HEAVY: sizzling grill\n"
						 "ACE: secret burger\n"
						 "PRIZE: kitchen pride\n\n"
						 "Premise: " +
							 trimTrailingSentencePunct(premise) + ". Characters: " + m_whiteLeader + " vs " +
							 m_blackLeader + "."}};
			std::string prompt = applyChatTemplate(msgs);
			std::string raw = generateText(prompt, 72, 0, 0.30f, kAssetGrammar, false);
			if (m_cancel.load() || raw.empty())
				return;

			std::istringstream iss(raw);
			std::string line;
			while (std::getline(iss, line))
			{
				if (line.starts_with("TONE:"))
				{
					std::string t = line.substr(5);
					NarratorText::collapseWhitespace(t);
					if (t.size() >= 6 && t.size() <= 48 && t != "comedic, chaotic, lively")
						m_tone = t;
				}
				else if (line.starts_with("PLACE:"))
				{
					std::string pl = line.substr(6);
					NarratorText::collapseWhitespace(pl);
					if (pl.size() >= 5 && pl.size() <= 60 && pl.find("greasy-spoon") == std::string::npos &&
						!NarratorText::containsChessJargon(pl, premise))
					{
						m_setting = trimTrailingSentencePunct(premise) + " in a " + pl;
					}
				}
			}
			m_assets = StoryWorld::parseAssetSheet(raw, m_assets);
		}

		// Builds a per-call sampler chain so DRY / logit biases / temperature / optional
		// GBNF grammar stay cleanly isolated without mutating shared cross-thread state.
		llama_sampler* createSampler(float temperature, const char* gbnfGrammar, bool useProseHistoryPenalties)
		{
			llama_sampler_chain_params sparams = llama_sampler_chain_default_params();
			llama_sampler* chain = llama_sampler_chain_init(sparams);

			if (gbnfGrammar == nullptr && !m_proseLogitBiases.empty())
			{
				llama_sampler_chain_add(chain,
										llama_sampler_init_logit_bias(llama_vocab_n_tokens(m_vocab),
																	  static_cast<int32_t>(m_proseLogitBiases.size()),
																	  m_proseLogitBiases.data()));
			}

			if (gbnfGrammar != nullptr)
			{
				if (llama_sampler* gram = llama_sampler_init_grammar(m_vocab, gbnfGrammar, "root"))
				{
					llama_sampler_chain_add(chain, gram);
				}
			}
			else
			{
				// DRY n-gram penalty kills repeated stock phrases across turns while leaving
				// 1-2 word character names untouched (allowed_length = 3).
				static const char* kDryBreakers[] = {"\n", ":", "\"", "*", ".", "!", "?"};
				int32_t nCtxTrain = std::max<int32_t>(2048, llama_model_n_ctx_train(m_model));
				llama_sampler_chain_add(
					chain, llama_sampler_init_dry(m_vocab, nCtxTrain, 0.80f, 1.75f, 3, 512, kDryBreakers, 7));

				// Gentle token repetition penalty so character names stay intact.
				llama_sampler_chain_add(chain, llama_sampler_init_penalties(128, 1.07f, 0.0f, 0.0f));

				// Seed DRY & penalty ring buffers with recent generated prose ONLY (never prompt labels).
				if (useProseHistoryPenalties && !m_storyHistory.empty())
				{
					std::string proseWindow;
					size_t keep = std::min<size_t>(6, m_storyHistory.size());
					for (size_t i = m_storyHistory.size() - keep; i < m_storyHistory.size(); ++i)
					{
						if (!proseWindow.empty())
							proseWindow += "\n";
						proseWindow += m_storyHistory[i];
					}
					auto histToks = tokenizeText(proseWindow, false, false);
					for (llama_token ht : histToks)
					{
						llama_sampler_accept(chain, ht);
					}
				}
			}

			llama_sampler_chain_add(chain, llama_sampler_init_min_p(0.06f, 1));
			llama_sampler_chain_add(chain, llama_sampler_init_top_p(0.92f, 1));
			llama_sampler_chain_add(chain, llama_sampler_init_temp(temperature));
			llama_sampler_chain_add(chain, llama_sampler_init_dist(nextSamplerSeed()));
			return chain;
		}

		// Evaluates prompt using KV-cache prefix reuse (with n_batch chunking and
		// identical-prompt retry guard) and decodes up to `maxTokens`.
		std::string generateText(const std::string& prompt, int maxTokens, int maxSentences, float temperature,
								 const char* gbnfGrammar, bool useProseHistoryPenalties)
		{
			if (!m_model || !m_ctx || !m_vocab)
				return "";

			std::vector<llama_token> tokens = tokenizeText(prompt, true, m_isChatModel);
			if (tokens.empty())
				return "";

			// Truncate from front cleanly if somehow oversized relative to context window.
			const size_t maxPromptTokens =
				(m_ctxCapacity > static_cast<uint32_t>(maxTokens + 32))
					? static_cast<size_t>(m_ctxCapacity - static_cast<uint32_t>(maxTokens) - 32)
					: 128;
			if (tokens.size() > maxPromptTokens)
			{
				tokens.erase(tokens.begin(), tokens.begin() + static_cast<ptrdiff_t>(tokens.size() - maxPromptTokens));
			}

			// KV Cache prefix match
			size_t commonPrefix = 0;
			while (commonPrefix < tokens.size() && commonPrefix < m_cachedPromptTokens.size() &&
				   tokens[commonPrefix] == m_cachedPromptTokens[commonPrefix])
			{
				commonPrefix++;
			}

			// CRITICAL: Always re-evaluate at least the final prompt token (commonPrefix <= size - 1)
			// so identical-prompt retries compute valid logits at index -1 instead of reading removed KV state.
			if (commonPrefix >= tokens.size() && !tokens.empty())
				commonPrefix = tokens.size() - 1;

			if (commonPrefix == 0 || (tokens.size() + static_cast<size_t>(maxTokens) + 16 >= m_ctxCapacity))
			{
				llama_memory_clear(llama_get_memory(m_ctx), true);
				m_cachedPromptTokens.clear();
				commonPrefix = 0;
			}
			else
			{
				llama_memory_seq_rm(llama_get_memory(m_ctx), 0, static_cast<llama_pos>(commonPrefix), -1);
			}

			auto decodeRange = [&](size_t startIdx) -> bool
			{
				const size_t chunkMax = std::max<size_t>(1, llama_n_batch(m_ctx));
				size_t pos = startIdx;
				while (pos < tokens.size())
				{
					if (m_cancel.load())
						return false;
					size_t nChunk = std::min(chunkMax, tokens.size() - pos);
					llama_batch batch = llama_batch_get_one(tokens.data() + pos, static_cast<int32_t>(nChunk));
					if (llama_decode(m_ctx, batch) != 0)
						return false;
					pos += nChunk;
				}
				return true;
			};

			if (!decodeRange(commonPrefix))
			{
				if (m_cancel.load())
					return "";
				llama_memory_clear(llama_get_memory(m_ctx), true);
				m_cachedPromptTokens.clear();
				if (!decodeRange(0))
					return "";
			}

			m_cachedPromptTokens = tokens;

			llama_sampler* sampler = createSampler(temperature, gbnfGrammar, useProseHistoryPenalties);
			struct SamplerGuard
			{
				llama_sampler* s;
				~SamplerGuard()
				{
					if (s)
						llama_sampler_free(s);
				}
			} guard{sampler};

			std::string result;
			char pieceBuf[256];
			const auto& tags = NarratorText::stopTags();
			bool insideThought = false;
			int extraThoughtBudget = 0;

			for (int i = 0; i < maxTokens + extraThoughtBudget; ++i)
			{
				if (m_cancel.load())
					break;

				llama_token token = LLAMA_TOKEN_NULL;
				try
				{
					// llama_sampler_sample already calls llama_sampler_accept internally.
					token = llama_sampler_sample(sampler, m_ctx, -1);
				}
				catch (const std::exception& e)
				{
					WeirdEngine::Logger::warning(std::string("[LlamaNarrator] Sampler exception: ") + e.what());
					break;
				}

				if (token == LLAMA_TOKEN_NULL)
					break;

				if (llama_vocab_is_eog(m_vocab, token) || token == llama_vocab_eot(m_vocab) ||
					token == llama_vocab_eos(m_vocab))
				{
					break;
				}

				if (llama_vocab_is_control(m_vocab, token))
				{
					// Handle thinking-channel start/end control tokens cleanly if a model forces them.
					int nCtrl = llama_token_to_piece(m_vocab, token, pieceBuf, sizeof(pieceBuf), 0, true);
					if (nCtrl > 0)
					{
						std::string ctrl(pieceBuf, static_cast<size_t>(nCtrl));
						if (ctrl.find("thought") != std::string::npos || ctrl == "<|channel>" || ctrl == "<think>")
						{
							insideThought = true;
							extraThoughtBudget = std::min(128, extraThoughtBudget + 64);
						}
						else if (ctrl == "<channel|>" || ctrl == "</think>")
						{
							insideThought = false;
							result.clear();
						}
						else if (ctrl.find("turn|") != std::string::npos ||
								 ctrl.find("end_of_turn") != std::string::npos ||
								 ctrl.find("im_end") != std::string::npos || ctrl.find("eot_id") != std::string::npos)
						{
							break;
						}
					}
					else
					{
						break;
					}
				}
				else
				{
					int nPiece = llama_token_to_piece(m_vocab, token, pieceBuf, sizeof(pieceBuf), 0, false);
					if (nPiece > 0)
					{
						std::string piece(pieceBuf, static_cast<size_t>(nPiece));
						result += piece;

						if (insideThought)
						{
							size_t closePos = result.find("<channel|>");
							size_t closeLen = 10;
							if (closePos == std::string::npos)
							{
								closePos = result.find("</think>");
								closeLen = 8;
							}
							if (closePos != std::string::npos)
							{
								result = result.substr(closePos + closeLen);
								insideThought = false;
							}
						}
						else
						{
							if (result.find("<|channel>thought") != std::string::npos ||
								result.find("<think>") != std::string::npos)
							{
								insideThought = true;
								extraThoughtBudget = std::min(128, extraThoughtBudget + 64);
							}
							else
							{
								// Stop if literal special tag ever appeared as plaintext.
								size_t tagPos = std::string::npos;
								for (const auto& tag : tags)
								{
									size_t p = result.find(tag);
									if (p != std::string::npos && (tagPos == std::string::npos || p < tagPos))
										tagPos = p;
								}
								if (tagPos != std::string::npos)
								{
									result.resize(tagPos);
									break;
								}

								// Abbreviation-aware sentence count cap (ignore leading newlines before prose starts).
								if (maxSentences > 0 && result.size() >= 18)
								{
									// Paragraph break after at least one complete sentence stops generation.
									if (piece.find('\n') != std::string::npos &&
										!NarratorText::findSentenceEnds(result).empty())
									{
										break;
									}
									auto ends = NarratorText::findSentenceEnds(result);
									if (static_cast<int>(ends.size()) >= maxSentences)
									{
										// Wait 1 extra token if the terminator landed right at buffer end inside a
										// possible ellipsis or quote tag (e.g. `"Wait!"` followed by `he yelled.`).
										bool endsOnQuote = (!result.empty() && result.back() == '"');
										if (!endsOnQuote || static_cast<int>(ends.size()) > maxSentences)
											break;
									}
								}
							}
						}
					}
				}

				llama_token nextTok[1] = {token};
				llama_batch nextBatch = llama_batch_get_one(nextTok, 1);
				if (llama_decode(m_ctx, nextBatch) != 0)
					break;
			}

			if (insideThought)
				return "";
			return result;
		}

		static void extractLeaderNames(const std::string& premise, std::string& whiteLeader, std::string& blackLeader)
		{
			const std::vector<std::string> delimiters = {" vs. ",	  " vs ",  " VS ", " Vs ", " versus ",
														 " against ", " and ", " / ",  " - ",  "\n"};

			size_t sepPos = std::string::npos;
			size_t sepLen = 0;
			for (const auto& delim : delimiters)
			{
				size_t pos = premise.find(delim);
				if (pos != std::string::npos && (sepPos == std::string::npos || pos < sepPos))
				{
					sepPos = pos;
					sepLen = delim.size();
				}
			}

			if (sepPos == std::string::npos)
			{
				whiteLeader = "White";
				blackLeader = "Black";
				return;
			}

			auto cleanEntity = [](std::string s) -> std::string
			{
				static const std::vector<std::string> leadPhrases = {
					"The clash between ",	 "The confrontation between ",
					"The showdown between ", "The rivalry between ",
					"Two rivals, ",			 "Between "};
				for (const auto& lp : leadPhrases)
				{
					if (s.starts_with(lp))
					{
						s.erase(0, lp.size());
						break;
					}
				}

				static const std::vector<std::string> stopWords = {
					" on ",		 " in ",	  " at ",	   " across ", " inside ",	" above ",
					" beneath ", " beneath ", " during ",  " before ", " of the ",	" from the ",
					" clashed",	 " faced",	  " fought",   " met",	   " battled",	" competed",
					" stared",	 " stepped",  " prepared", " engaged", " collided", " squared"};
				for (const auto& sw : stopWords)
				{
					size_t p = s.find(sw);
					if (p != std::string::npos && p > 2)
						s.resize(p);
				}

				size_t punct = s.find_first_of("\n\r.?!:;,");
				if (punct != std::string::npos)
					s.resize(punct);

				size_t first = s.find_first_not_of(" \"'*`");
				size_t last = s.find_last_not_of(" \"'*`");
				if (first == std::string::npos)
					return "";
				s = s.substr(first, last - first + 1);
				if (!s.empty() && s[0] >= 'a' && s[0] <= 'z')
					s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
				return s;
			};

			auto isValid = [](const std::string& name) -> bool
			{
				if (name.size() < 2 || name.size() > 30)
					return false;
				std::istringstream iss(name);
				std::string w;
				int words = 0;
				while (iss >> w)
					++words;
				return words >= 1 && words <= 3;
			};

			std::string n1 = cleanEntity(premise.substr(0, sepPos));
			std::string n2 = cleanEntity(premise.substr(sepPos + sepLen));
			whiteLeader = isValid(n1) ? n1 : "White";
			blackLeader = isValid(n2) ? n2 : "Black";
		}

		static std::string escapeJson(const std::string& input)
		{
			std::string output;
			output.reserve(input.size() + 8);
			for (char c : input)
			{
				if (c == '"')
					output += "\\\"";
				else if (c == '\\')
					output += "\\\\";
				else if (c == '\n')
					output += "\\n";
				else if (c == '\r')
					continue;
				else if (c == '\t')
					output += " ";
				else
					output += c;
			}
			return output;
		}

		void logDatasetEntry(int step, int fullMoveNumber, const std::string& whiteSan, const std::string& whiteQuality,
							 const std::string& whiteEval, const std::string& blackSan, const std::string& blackQuality,
							 const std::string& blackEval, const std::string& eventText, const std::string& contextText,
							 const std::string& promptText, const std::string& storyText)
		{
			std::string json = "{\"step\":" + std::to_string(step) +
							   ",\"full_move\":" + std::to_string(fullMoveNumber) + ",\"genre\":\"" +
							   escapeJson(m_genreId) + "\"" + ",\"white_san\":\"" + escapeJson(whiteSan) + "\"" +
							   ",\"white_quality\":\"" + escapeJson(whiteQuality) + "\"" + ",\"white_eval\":\"" +
							   escapeJson(whiteEval) + "\"" + ",\"black_san\":\"" + escapeJson(blackSan) + "\"" +
							   ",\"black_quality\":\"" + escapeJson(blackQuality) + "\"" + ",\"black_eval\":\"" +
							   escapeJson(blackEval) + "\"" + ",\"event\":\"" + escapeJson(eventText) + "\"" +
							   ",\"context\":\"" + escapeJson(contextText) + "\"" + ",\"prompt\":\"" +
							   escapeJson(promptText) + "\"" + ",\"story\":\"" + escapeJson(storyText) + "\"}";
			WeirdEngine::Logger::log("[Story Dataset Export] " + json);
		}

		void logMatchSummary(const std::string& conclusion)
		{
			WeirdEngine::Logger::log("==================== MATCH STORY CHRONICLE ====================");
			WeirdEngine::Logger::log("Genre: " + m_genreLabel + " | Rivals: " + m_whiteLeader + " vs " + m_blackLeader);
			WeirdEngine::Logger::log("Premise: " + m_activePremise);
			for (size_t i = 0; i < m_storyHistory.size(); ++i)
			{
				WeirdEngine::Logger::log("[" + std::to_string(i + 1) + "] " + m_storyHistory[i]);
			}
			WeirdEngine::Logger::log("Conclusion: " + conclusion);
			WeirdEngine::Logger::log("===============================================================");
		}

		void unload()
		{
			m_cancel.store(true);
			m_cachedPromptTokens.clear();
			m_proseLogitBiases.clear();
#ifdef WEIRDCHESS_HAS_LLAMA_COMMON
			m_chatTemplates.reset();
#endif
			if (m_ctx)
			{
				llama_free(m_ctx);
				m_ctx = nullptr;
			}
			if (m_model)
			{
				llama_model_free(m_model);
				m_model = nullptr;
			}
			m_vocab = nullptr;
			m_isChatModel = false;
			m_rawChatTemplate.clear();
			m_loadedPath.clear();
		}

		llama_model* m_model = nullptr;
		const llama_vocab* m_vocab = nullptr;
		llama_context* m_ctx = nullptr;
#ifdef WEIRDCHESS_HAS_LLAMA_COMMON
		common_chat_templates_ptr m_chatTemplates;
#endif
		bool m_isChatModel = false;
		std::string m_rawChatTemplate;
		std::string m_loadedPath;
		uint32_t m_ctxCapacity = 2048;
		std::vector<llama_logit_bias> m_proseLogitBiases;

		std::string m_device = "cpu";
		int m_gpuLayers = 99;
		int m_threadCount = 4;
		bool m_enableQuietBatching = true;

		mutable std::mutex m_configMutex;
		int64_t m_configuredSeed = -1;
		std::string m_configuredPremise;
		std::string m_activePremise;
		std::string m_introUserPrompt;
		std::mt19937_64 m_rng;

		std::string m_genreId = "pirates";
		std::string m_genreLabel = "Pirate Armada";
		std::string m_setting = "rain-lashed Caribbean strait between jagged reefs and rival warships";
		std::string m_tone = "salty, tense, swashbuckling";
		PieceAssets m_assets;
		std::string m_whiteLeader = "White";
		std::string m_blackLeader = "Black";

		StoryWorld::StateTracker m_stateTracker;
		std::vector<std::string> m_storyHistory;
		std::vector<TurnRecord> m_turnHistory;
		std::vector<llama_token> m_cachedPromptTokens;
		std::vector<MoveAnnotation> m_pendingMoves;
		int m_turnIndex = 0;

		std::atomic<bool> m_cancel{false};
	};
} // namespace wchess

/*
*	ChessGM, a free UCI / Xboard chess engine
*	Copyright (C) 2023 Ilyin Yegor
*
*	ChessGM is free software : you can redistribute it and /or modify
*	it under the terms of the GNU General Public License as published by
*	the Free Software Foundation, either version 3 of the License, or
*	(at your option) any later version.
*
*	ChessGM is distributed in the hope that it will be useful,
*	but WITHOUT ANY WARRANTY; without even the implied warranty of
*	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.See the
*	GNU General Public License for more details.
*
*	You should have received a copy of the GNU General Public License
*	along with ChessGM. If not, see <https://www.gnu.org/licenses/>.
*/

#pragma once
#include <array>
#include <atomic>
#include <mutex>
#if defined(__AVX2__)
#include <immintrin.h>
#endif

#include "Chess/Defs.h"
#include "Scores.h"

/*
*	TranspositionTable(.h/.cpp) contains the implementation of, well, transposition table.
*
*	A transposition table is a hash table used to store search hash:
*		the score, the best move, some data to correctly use those two.
*/

namespace engine {
	enum EntryType : u8 {
		NON_PV = 0,
		PV = 1,

		EXACT = 0b010,
		BETA = 0b100,
		ALPHA = 0b110
	};

	constexpr u8 ENTRY_BOUND_MASK = EXACT | BETA | ALPHA;

	// A single record in the transposition table
	struct TableEntry final {
		alignas(std::atomic_ref<Hash>::required_alignment) Hash hash;	 //	8b | Used to ensure that the found position in the table is what we looked for
		alignas(std::atomic_ref<u16>::required_alignment) u16 move;	     //	2b | The best move (only the move data without its score)
		alignas(std::atomic_ref<Value>::required_alignment) Value value; // 2b | The found position value
		alignas(std::atomic_ref<u16>::required_alignment) u16 age;	     // 2b | The age of the entry is used to replace the old nodes that cannot be used anymore. Actually, it is the move count of the position
		alignas(std::atomic_ref<u8>::required_alignment) u8 depth;	     // 1b | The depth where the entry was recorded
		alignas(std::atomic_ref<EntryType>::required_alignment) EntryType type; // 1b | The type of the entry, allows to understand when to use/replace the node

		CM_PURE constexpr bool isPvNode() const noexcept {
			return type & PV;
		}

		CM_PURE constexpr EntryType getBoundType() const noexcept {
			return EntryType(type & ENTRY_BOUND_MASK);
		}
	};

	static_assert(sizeof(TableEntry) == 16);

	// ChessGM uses several entries for the same hash with different replacement policies.
	struct TableEntryCluster final {
		// Main entry prefers deeper results and can be replaced when it ages
		TableEntry mainEntry;

		// A collision that leaves the main entry intact replaces this slot
		TableEntry auxEntry;
	};

	static_assert(sizeof(TableEntryCluster) == sizeof(TableEntry) * 2);

	// The class of the transposition table. Contains an array of TableEntries and manages it.
	class TranspositionTable final {
	public:
		constexpr inline static u32 DEFAULT_SIZE_MB = 256;
		constexpr inline static u32 MAX_SIZE_MB = sizeof(size_t) > 4 ? 4096 : 1024;

	private:
		static TableEntryCluster* s_table;
		static uint32_t s_tableSize;
		static u16 s_rootAge;
		static inline bool s_concurrent = false;
		struct Stripe final {
			std::mutex writer;
			std::atomic<u64> sequence { 0 };
		};
		static std::array<Stripe, 4096> s_stripes;

		template<class T>
		static T loadField(T& field) noexcept {
			return std::atomic_ref<T>(field).load(std::memory_order_relaxed);
		}

		static TableEntry loadEntry(TableEntry& entry, Hash hash) noexcept {
			return TableEntry {
				.hash = hash,
				.move = loadField(entry.move),
				.value = loadField(entry.value),
				.age = loadField(entry.age),
				.depth = loadField(entry.depth),
				.type = loadField(entry.type)
			};
		}

		static void writeEntry(TableEntry& entry, const TableEntry& value, Stripe* stripe) noexcept {
			if (!stripe) {
				entry = value;
				return;
			}

			const u64 sequence = stripe->sequence.load(std::memory_order_relaxed);
			stripe->sequence.store(sequence + 1, std::memory_order_relaxed);
			// A reader that sees any of the stores below must also see the odd
			// sequence or a later value at its final sequence check.
			std::atomic_thread_fence(std::memory_order_release);
			std::atomic_ref(entry.hash).store(value.hash, std::memory_order_relaxed);
			std::atomic_ref(entry.move).store(value.move, std::memory_order_relaxed);
			std::atomic_ref(entry.value).store(value.value, std::memory_order_relaxed);
			std::atomic_ref(entry.age).store(value.age, std::memory_order_relaxed);
			std::atomic_ref(entry.depth).store(value.depth, std::memory_order_relaxed);
			std::atomic_ref(entry.type).store(value.type, std::memory_order_relaxed);
			stripe->sequence.store(sequence + 2, std::memory_order_release);
		}

	public:
		static bool init();
		static bool setSize(u32 sizeMB);
		static u32 sizeMB();
		static void clear();
		static void destroy();

		INLINE static void setRootAge(const u16 age) {
			s_rootAge = age;
		}

		// Configure before starting helpers and after joining them.
		static void setConcurrent(bool enabled) noexcept {
			s_concurrent = enabled;
		}

		INLINE static void prefetch(Hash hash) noexcept {
#if defined(__AVX2__)
			_mm_prefetch(reinterpret_cast<const char*>(s_table + hash % s_tableSize), _MM_HINT_T0);
#else
			(void)hash;
#endif
		}

		// In concurrent searches, the caller owns the snapshot.
		template<bool MainOnly = false>
		CM_PURE static const TableEntry* probe(const Hash hash, TableEntry& snapshot) {
			assert(s_tableSize != 0);

			const uint32_t index = hash % s_tableSize;
			TableEntryCluster& cluster = s_table[index];
			if (!s_concurrent) {
				return cluster.mainEntry.hash == hash
					? &cluster.mainEntry
					: !MainOnly && cluster.auxEntry.hash == hash
						? &cluster.auxEntry
						: nullptr;
			}

			const auto& sequence = s_stripes[index % s_stripes.size()].sequence;
			const u64 before = sequence.load(std::memory_order_acquire);
			if (before & 1) {
				return nullptr;
			}

			TableEntry* entry = loadField(cluster.mainEntry.hash) == hash
				? &cluster.mainEntry
				: !MainOnly && loadField(cluster.auxEntry.hash) == hash
					? &cluster.auxEntry
					: nullptr;
			if (!entry) {
				return nullptr;
			}

			const TableEntry result = loadEntry(*entry, hash);
			// If any field came from a later writer, this pairs with its
			// release fence and forces the final check to reject the snapshot.
			std::atomic_thread_fence(std::memory_order_acquire);
			if (sequence.load(std::memory_order_relaxed) != before) {
				return nullptr;
			}
			snapshot = result;
			return &snapshot;
		}

		// The two slots have different replacement policies.
		INLINE static void tryRecord(
			const EntryType type,
			const Hash hash,
			const u16 move,
			Value value,
			const u16 age,
			const u8 depth,
			const Depth ply
		) {
			assert(s_tableSize != 0);

			const uint32_t index = hash % s_tableSize;
			Stripe* stripe = s_concurrent ? &s_stripes[index % s_stripes.size()] : nullptr;
			std::unique_lock<std::mutex> lock;
			TableEntryCluster* entry = &s_table[index];
			TableEntry snapshot;
			if (stripe) {
				lock = std::unique_lock(stripe->writer);
				snapshot = TableEntry {
					.hash = loadField(entry->mainEntry.hash),
					.move = 0,
					.value = 0,
					.age = loadField(entry->mainEntry.age),
					.depth = loadField(entry->mainEntry.depth),
					.type = loadField(entry->mainEntry.type)
				};
			}
			const TableEntry& mainEntry = stripe ? snapshot : entry->mainEntry;

			if (isMateValue(value)) {
				value = Value(value + (value > 0 ? ply : -ply));
			}

			// Checking if the old main entry must be replaced
			if (
				mainEntry.type == 0 // If type is 0 then it is a never-used empty entry
				|| mainEntry.age + 4 <= s_rootAge // The entry already aged
				|| depth > mainEntry.depth // A more deep searched entry is prefered
				|| (depth == mainEntry.depth						// If the entry is as deep as an already found
					&& (type & PV) >= (mainEntry.type & PV)			// and it is not a Non-PV node while the written one is PV
					&& (type & ENTRY_BOUND_MASK) <= mainEntry.getBoundType())	// and its bound type is better, than we overwrite the entry
			) {
				writeEntry(entry->mainEntry, TableEntry { .hash = hash, .move = move, .value = value, .age = age, .depth = depth, .type = type }, stripe);
			} else if (mainEntry.hash != hash) { // Otherwise, check if the auxiliary entry must be replaced
				writeEntry(entry->auxEntry, TableEntry { .hash = hash, .move = move, .value = value, .age = age, .depth = depth, .type = type }, stripe);
			}
		}
	};
}

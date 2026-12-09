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

#include "TranspositionTable.h"
#include <cstdlib>
#include <cstring>

namespace engine {
	constexpr size_t CLUSTERS_PER_MB = 1024 * 1024 / sizeof(TableEntryCluster);

	TableEntryCluster* TranspositionTable::s_table = nullptr;
	uint32_t TranspositionTable::s_tableSize = 0;
	u16 TranspositionTable::s_rootAge = 0;
	std::array<TranspositionTable::Stripe, 4096> TranspositionTable::s_stripes {};

	bool TranspositionTable::init() {
		return s_table || setSize(DEFAULT_SIZE_MB);
	}

	bool TranspositionTable::setSize(u32 sizeMB) {
		if (!sizeMB || sizeMB > MAX_SIZE_MB) {
			return false;
		}

		u32 sizeInNodes = u32(sizeMB * CLUSTERS_PER_MB);
		if (s_tableSize == sizeInNodes) {
			return true;
		}

		auto* table = static_cast<TableEntryCluster*>(calloc(sizeInNodes, sizeof(TableEntryCluster)));
		if (!table) {
			return false;
		}

		free(s_table);
		s_table = table;
		s_tableSize = sizeInNodes;
		return true;
	}

	u32 TranspositionTable::sizeMB() {
		return u32(s_tableSize / CLUSTERS_PER_MB);
	}

	void TranspositionTable::clear() {
		if (s_table) {
			memset(s_table, 0, size_t(s_tableSize) * sizeof(TableEntryCluster));
		}
		s_rootAge = 0;
	}

	void TranspositionTable::destroy() {
		if (s_table) {
			free(s_table);
			s_table = nullptr;
			s_tableSize = 0;
		}
	}
}

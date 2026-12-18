// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "sort_inventory_command.h"

namespace mmo
{
	SortInventoryCommand::SortInventoryCommand(ISortInventoryCommandContext& context) noexcept
		: m_context(context)
	{
	}

	InventoryResult<void> SortInventoryCommand::Execute()
	{
		if (!m_context.IsOwnerAlive())
		{
			return InventoryResult<void>::Failure(inventory_change_failure::YouAreDead);
		}

		if (const auto result = m_context.SortCarriedItems(); result != inventory_change_failure::Okay)
		{
			return InventoryResult<void>::Failure(result);
		}

		return InventoryResult<void>::Success();
	}

	const char* SortInventoryCommand::GetDescription() const noexcept
	{
		return "Sort inventory";
	}
}

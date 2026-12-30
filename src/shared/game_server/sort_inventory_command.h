// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "inventory_command.h"

namespace mmo
{
	/// What SortInventoryCommand needs from the inventory.
	class ISortInventoryCommandContext
	{
	public:
		virtual ~ISortInventoryCommandContext() = default;

		/// Checks if the inventory owner is alive.
		[[nodiscard]] virtual bool IsOwnerAlive() const = 0;

		/// Stacks up and sorts the carried items, and apart from them the content of the realm bags.
		/// @returns inventory_change_failure::Okay on success, otherwise the first failure. The kind of bags that failed
		///          was not changed, the other one may have been sorted.
		virtual InventoryChangeFailure SortCarriedItems() = 0;
	};

	/// Stacks up and sorts the items in the backpack and the equipped bags. Equipment, the bank and
	/// quivers are left alone.
	class SortInventoryCommand final : public IInventoryCommand
	{
	public:
		/// @param context The inventory to sort.
		explicit SortInventoryCommand(ISortInventoryCommandContext& context) noexcept;

	public:
		/// @copydoc IInventoryCommand::Execute
		InventoryResult<void> Execute() override;

		/// @copydoc IInventoryCommand::GetDescription
		const char* GetDescription() const noexcept override;

	private:
		ISortInventoryCommandContext& m_context;
	};
}

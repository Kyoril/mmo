// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "link_login.h"

#include "game_protocol/node_ticket.h"

#include <functional>

namespace mmo
{
	/// Fills a value with secure randomness, false if there is none.
	using NonceGenerator = std::function<bool(game::NodeNonce& out)>;

	/// The first packet of a link whose sides know a secret from the hub, in both directions.
	struct LinkHello
	{
		/// Who speaks.
		LinkKind kind = LinkKind::Worker;

		/// The number of the one who speaks.
		uint64 number = 0;

		/// The number of the link, for those whose links have one.
		uint64 link = 0;
		game::NodeNonce nonce{};

		void Write(io::Writer& writer) const;
		[[nodiscard]] bool Read(io::Reader& reader);
	};

	/// One side of the proof that both know the secret. The caller proves it first.
	class LinkProof final
	{
	public:
		explicit LinkProof(bool isCaller, const NonceGenerator& generate = &game::GenerateNonce);

		/// Whether there is a random number. Without one the link must not be used.
		[[nodiscard]] bool IsUsable() const { return m_isUsable; }

		/// Gets the own random number, for the hello.
		[[nodiscard]] const game::NodeNonce& GetNonce() const { return m_ownNonce; }

		/// The hello of the other side has arrived.
		void SetOther(const game::NodeNonce& nonce, const game::NodeKey& secret);

		/// Gets what to send.
		[[nodiscard]] game::NodeKey GetOwnProof() const { return Compute(m_isCaller); }

		/// Checks what the other side sent.
		[[nodiscard]] bool Check(const game::NodeKey& proof) const;

	private:
		[[nodiscard]] game::NodeKey Compute(bool ofCaller) const;

	private:
		bool m_isCaller;
		game::NodeNonce m_ownNonce{};

		/// After the number, which it is about.
		bool m_isUsable;
		game::NodeNonce m_otherNonce{};
		game::NodeKey m_secret{};
	};
}

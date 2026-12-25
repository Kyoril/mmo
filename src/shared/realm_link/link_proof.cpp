// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "link_proof.h"

namespace mmo
{
	void LinkHello::Write(io::Writer& writer) const
	{
		writer << io::write<uint8>(kind) << io::write<uint64>(number) << io::write<uint64>(link) << io::write_range(nonce);
	}

	bool LinkHello::Read(io::Reader& reader)
	{
		uint8 readKind = 0;
		if (!(reader >> io::read<uint8>(readKind) >> io::read<uint64>(number) >> io::read<uint64>(link) >> io::read_range(nonce)))
		{
			return false;
		}
		kind = static_cast<LinkKind>(readKind);
		return true;
	}

	LinkProof::LinkProof(const bool isCaller, const NonceGenerator& generate)
		: m_isCaller(isCaller)
		, m_isUsable(generate(m_ownNonce))
	{
	}

	void LinkProof::SetOther(const game::NodeNonce& nonce, const game::NodeKey& secret)
	{
		m_otherNonce = nonce;
		m_secret = secret;
	}

	bool LinkProof::Check(const game::NodeKey& proof) const
	{
		return game::ConstantTimeEquals(proof, Compute(!m_isCaller));
	}

	game::NodeKey LinkProof::Compute(const bool ofCaller) const
	{
		const game::NodeNonce& callerNonce = m_isCaller ? m_ownNonce : m_otherNonce;
		const game::NodeNonce& calledNonce = m_isCaller ? m_otherNonce : m_ownNonce;
		return ofCaller ? game::ComputeClientProof(m_secret, calledNonce, callerNonce) : game::ComputeNodeProof(m_secret, calledNonce, callerNonce);
	}
}

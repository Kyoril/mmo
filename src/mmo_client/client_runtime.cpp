#include "client_runtime.h"

#include "base/macros.h"
#include "net/login_connector.h"
#include "net/realm_connector.h"

#include <chrono>

namespace mmo
{
	/// @copydoc ClientRuntime::Initialize
	void ClientRuntime::Initialize()
	{
		ASSERT(!IsInitialized());

		m_networkIo = std::make_unique<asio::io_service>();
		m_networkWork = std::make_unique<asio::io_service::work>(*m_networkIo);
		m_loginConnector = std::make_shared<LoginConnector>(*m_networkIo);
		m_realmConnector = std::make_shared<RealmConnector>(*m_networkIo);
	}

	/// @copydoc ClientRuntime::Shutdown
	void ClientRuntime::Shutdown()
	{
		if (m_realmConnector)
		{
			m_realmConnector->resetListener();
			m_realmConnector->close();
		}

		if (m_loginConnector)
		{
			m_loginConnector->resetListener();
			m_loginConnector->close();
		}

		m_networkWork.reset();
		if (m_networkIo)
		{
			m_networkIo->stop();
			m_networkIo->reset();
		}

		m_realmConnector.reset();
		m_loginConnector.reset();
		m_networkIo.reset();
	}

	/// @copydoc ClientRuntime::PollNetwork
	void ClientRuntime::PollNetwork()
	{
		if (!m_networkIo)
		{
			return;
		}

		// One handler reads at most 4 KB. With a single one per frame, everything the server sends piles
		// up as soon as the frame rate is low, and the movement of others comes in later and later. The
		// limit keeps a flood from stopping the picture.
		constexpr auto maxDuration = std::chrono::milliseconds(8);
		const auto start = std::chrono::steady_clock::now();
		while (m_networkIo && m_networkIo->poll_one() > 0)
		{
			if (std::chrono::steady_clock::now() - start >= maxDuration)
			{
				break;
			}
		}
	}

	/// @copydoc ClientRuntime::IsInitialized
	bool ClientRuntime::IsInitialized() const
	{
		return m_loginConnector != nullptr && m_realmConnector != nullptr;
	}

	/// @copydoc ClientRuntime::GetLoginConnector
	LoginConnector& ClientRuntime::GetLoginConnector() const
	{
		ASSERT(m_loginConnector);
		return *m_loginConnector;
	}

	/// @copydoc ClientRuntime::GetRealmConnector
	RealmConnector& ClientRuntime::GetRealmConnector() const
	{
		ASSERT(m_realmConnector);
		return *m_realmConnector;
	}
}

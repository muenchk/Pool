#pragma once

using namespace CommonLib;

namespace ServerN
{

	class ObjectRegistry
	{
	private:
		/// <summary>
		/// map of currently connected and active clients
		/// </summary>
		std::unordered_map<FormID, Ref<Network::Computer>> _connectedClients;

		struct HandleEntry
		{
			
		};

		std::unordered_map<

	public:
	};
}

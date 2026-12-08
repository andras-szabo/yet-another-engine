module;

export module Asset;

#if defined ( __INTELLISENSE__ )
#include <memory>
#include <mutex>

#include "GUID.ixx"
#else
import GUID;
import std;
#endif;

namespace Engine
{
	export enum class AssetType
	{
		Undefined = 0,

		Scene = 1,
		Texture = 2,
		StaticMesh = 3,
	};

	export class IAssetRef
	{
	public:
		virtual GUID Guid() const = 0;
	};

	export enum class AssetLoadingState
	{
		None = 0,
		Loading = 1,
		Loaded = 2
	};

	export struct AssetState
	{	
		mutable std::mutex mutex;
		AssetLoadingState state{ AssetLoadingState::None };
		int latestRevision { 1 };

		AssetState(AssetLoadingState state_) : state(state_) {}
	};

	export struct WeakAssetRecord
	{
		std::weak_ptr<void> assetPtr;
		std::weak_ptr<AssetState> assetState;
	};

	export struct AssetRecord
	{
		std::shared_ptr<void> assetPtr;
		std::shared_ptr<AssetState> assetState;
	};

	export template<typename T>
	class AssetRef : public IAssetRef
	{
	public:
		AssetRef(GUID guid) : _guid(guid)
		{}

		AssetRef(GUID guid, std::shared_ptr<T> ptr, std::shared_ptr<AssetState> state) : 
			_guid(guid), _ptr(ptr), _state{ state }
		{}

		AssetRef() = default;

		AssetRef(const AssetRef& other):
			_guid(other._guid),
			_ptr(other._ptr),
			_state(other._state)
		{
		}

		AssetRef& operator=(std::shared_ptr<T> ptr) noexcept
		{
			Assign(ptr);
			return *this;
		}

		virtual GUID Guid() const override;
		T* Ptr();

		void Assign(std::shared_ptr<T> ptr) noexcept 
		{ 
			_state.reset();

			if (!ptr) 
			{ 
				_ptr.reset();
			}
			else 
			{ 
				_ptr = ptr; 
			}
		}

		bool IsLoaded() const
		{
			return _ptr != nullptr;
		}

	private:
		GUID _guid;
		std::shared_ptr<T> _ptr { nullptr };
		std::shared_ptr<AssetState> _state{ nullptr };
	};

	template <typename T>
	GUID AssetRef<T>::Guid() const
	{
		return _guid;
	}

	template <typename T>
	T* AssetRef<T>::Ptr()
	{
		return _ptr.get();
	}

} // namespace Engine
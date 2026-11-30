module;

export module Asset;

#if defined ( __INTELLISENSE__ )
#include <memory>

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

	export using AssetRefCallbackFn = void(*)(IAssetRef&);

	export template<typename T>
	class AssetRef : public IAssetRef
	{
	public:
		AssetRef(GUID guid) : _guid(guid)
		{}

		AssetRef(GUID guid, std::shared_ptr<T> ptr) : _guid(guid), _ptr(ptr)
		{}

		AssetRef() = default;

		AssetRef(const AssetRef& other):
			_guid(other._guid),
			_ptr(other._ptr),
			_onAssetRefCopied(other._onAssetRefCopied)
		{
			if (_onAssetRefCopied != nullptr)
			{
				_onAssetRefCopied(*this);
			}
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
			if (!ptr) { _ptr.reset();}
			else { _ptr = ptr; }
		}

		void NotifyOnAssetChanged()
		{
			// Do something
		}

	private:
		GUID _guid;
		std::shared_ptr<T> _ptr { nullptr };

		AssetRefCallbackFn _onAssetRefCopied { nullptr };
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
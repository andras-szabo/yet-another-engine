module;

#include "engine_core_api.h"
#include "LoggerMacros.h"

export module AssetDatabase;

#if defined ( __INTELLISENSE__ )
#include <filesystem>
#include <future>
#include <span>
#include <unordered_map>

#include "Asset.ixx"
#include "EngineError.ixx"
#include "FileWatcher.ixx"
#include "Guid.ixx"
#include "Logger.ixx"
#else
import Asset;
import GUID;
import Error;
import FileWatcher;
import Logger;

import std;
#endif

namespace Engine
{
	/// <summary>
	/// A function that, given a path, reads the file, and turns it into some kind of
	/// deserialized blob of data, which you'll be able to cast to a specific type of
	/// asset with static_pointer_cast.
	/// </summary>
	export using AssetLoaderFn = std::shared_ptr<void>(*)(const std::string_view path);

	/// <summary>
	/// A function that, given a path and a type-erased pointer to an asset, serializes
	/// the asset and writes it to disk at the given path.
	/// </summary>
	export using AssetSaverFn = Engine::Expected<void>(*)(const std::string_view path, const std::shared_ptr<void> assetPtr);

	/// <summary>
	/// A function that creates a new asset of some type, returning a type-erased pointer
	/// to the newly created asset.
	/// </summary>
	export using AssetCreatorFn = Engine::Expected<std::shared_ptr<void>>(*)();

	struct AssetDatabase_Impl;

	export class ENGINE_CORE_API AssetDatabase
	{
	private:	
		AssetDatabase_Impl* _impl { nullptr };

	public:
		AssetDatabase();
		~AssetDatabase();

		AssetDatabase(const AssetDatabase& other) = delete;
		AssetDatabase& operator=(const AssetDatabase& other) = delete;

		AssetDatabase(AssetDatabase&& other);
		AssetDatabase& operator=(AssetDatabase&& other);

		int GetAssetCount() const;

		Engine::Expected<void> PopulateFromFolder(const std::filesystem::path& path);
		Engine::AssetType IsAssetFile(const std::filesystem::directory_entry& directoryEntry) const;

		void Update(std::span<const Engine::FileChangeEvent> fileChangeEvents);

		Engine::Expected<void> TryAddNewAsset(const std::filesystem::directory_entry& entry, AssetType assetType);
		Engine::Expected<void> TryRemoveAsset(const std::filesystem::directory_entry& entry, AssetType assetType);
		Engine::Expected<void> TryRenameAsset(const std::filesystem::directory_entry& entry, 
			const std::filesystem::directory_entry& oldEntry,
			AssetType assetType);

		Engine::Expected<Engine::GUID> CreateNewAsset(const std::filesystem::path& path, 
			AssetType assetType, 
			std::optional<Engine::GUID> guid = std::nullopt);

		const std::unordered_map<std::string, Engine::GUID>& GetAssetGUIDsByPath() const;

		template <typename T>
		bool IsAssetLoaded(const AssetRef<T>& assetRef) const;

		bool IsAssetLoaded(const Engine::GUID guid) const;

		// TODO - should we even allow this? Maybe not; and we should just always use AssetRefs.
		template <typename T>
		Engine::Expected<T*> LoadAsset(AssetRef<T>& assetRef);

		// TODO - should we even allow this? Maybe not; and we should just always use AssetRefs.
		template <typename T>
		std::future<Expected<std::shared_ptr<T>>> LoadAssetByPath(const std::filesystem::path& path);

		// TODO: Instead of returning a future, we should return an AssetRef<T> that is in the
		//		 appropriate loading state, and call back to it when it's done loading or
		//		 failed or whatever.
		template <typename T>
		std::future<Expected<AssetRef<T>>> LoadAssetRefByPathAsync(const std::filesystem::path& path);

		template <typename T>
		Engine::Expected<AssetRef<T>> LoadAssetRefByPath(const std::filesystem::path& path);

		Engine::Expected<void> SaveAsset(const Engine::GUID guid);

		template <typename T>
		bool ReleaseAsset(AssetRef<T>& assetRef);

		bool ReleaseAsset(const Engine::GUID guid);

		Engine::Expected<Engine::GUID> GetGuidByPath(std::string_view path) const;

		Engine::Expected<void> RegisterAssetLoader(const std::string& extension, AssetLoaderFn loaderFn);
		Engine::Expected<void> RegisterAssetSaver(const std::string& extension, AssetSaverFn saverFn);
		Engine::Expected<void> RegisterAssetCreator(const std::string& extension, AssetCreatorFn creatorFn);

	private:
		bool DoesMatchFilter(const std::filesystem::directory_entry& directoryEntry) const;
		bool DoesMetaFileExist(const std::filesystem::directory_entry& directoryEntry, std::filesystem::path& metaFilePath) const;
		Engine::GUID CreateAssetMetaFile(Engine::AssetType assetType, 
			const std::filesystem::path& metaFilePath,
			std::optional<Engine::GUID> guid = std::nullopt) const;
		bool TryExtractGuidAndAssetTypeFromMetaFile(const std::filesystem::path& metaFilePath, 
			Engine::GUID& _guid, 
			Engine::AssetType& type) const;

		Expected<std::shared_ptr<void>> LoadAssetByGuid(const Engine::GUID guid);
		Expected<std::shared_ptr<void>> LoadAssetByPath(const std::filesystem::path& path);

		void RegisterAssetChangeCallback(IAssetRef& ref);

		std::string AssetTypeToString(Engine::AssetType assetType) const;
	};

	template <typename T>
	bool AssetDatabase::IsAssetLoaded(const AssetRef<T>& assetRef) const
	{
		return IsAssetLoaded(assetRef.Guid());
	}

	template <typename T>
	Engine::Expected<T*> AssetDatabase::LoadAsset(AssetRef<T>& assetRef)
	{
		Expected<std::shared_ptr<void>> loadedAssetPtr = LoadAssetByGuid(assetRef.Guid());
		if (loadedAssetPtr.has_value())
		{
			assetRef.Assign(std::static_pointer_cast<T>(loadedAssetPtr.value()));
			return assetRef.Ptr();
		}

		return loadedAssetPtr.error();
	}

	// TODO - a job system, and things to consider about std::future.
	// - it can technically still throw.
	// - std::async futures block in their destructor; futures from a std::promise or a packaged task don't do this.
	// - std::async futures can't be cancelled.
	// - one workaround, e.g.:
	//		 struct AsyncOp<T>
	//		 {
	//				std::future<Expected<T>> future;
	//				std::stop_source stop;	// call stop.request_stop() to cancel,
	//										// and the future should check stop.stop_requested() periodically.
	//		 };
	//		
	//	But other nice things to get with a job system and a custom task:
	//	- cancellation before starting, continuations, priorities, thread selection
	template <typename T>
	std::future<Expected<std::shared_ptr<T>>> AssetDatabase::LoadAssetByPath(const std::filesystem::path& path)
	{
		return std::async(std::launch::async, [this, path]() -> Expected<std::shared_ptr<T>>
			{
				Expected<std::shared_ptr<void>> loadedAssetPtr = LoadAssetByPath(path);
				if (loadedAssetPtr.has_value())
				{
					return Expected<std::shared_ptr<T>>(std::static_pointer_cast<T>(loadedAssetPtr.value()));
				}
				
				return Unexpected{ loadedAssetPtr.error() };
			});
	}

	void AssetDatabase::RegisterAssetChangeCallback(IAssetRef& ref)
	{
		std::println("  Would register asset change callback now.");
		const auto guid = ref.Guid();

		// Add to a list of asset refs that are listening for changes to this asset.
		// AssetRefsToNotifyOnChange.push_back(&ref); or something
	}


	template <typename T>
	Expected<AssetRef<T>> AssetDatabase::LoadAssetRefByPath(const std::filesystem::path& path)
	{
		// 1.) Check if we have a guid for this path. If not, return unexpected error.
		// 2.) Check if we have the asset loaded. If so, return an AssetRef<T> with the guid and the
		//	   loaded asset. The AssetRef<T> should be registered, in case the asset is modified on
		//	   disk, so that the AssetRef<T> can be notified and updated.
		// 3.) If the asset is not loaded, load the asset - for now, do it synchronously, but
		//	   later we should do it asynchronously, and return an AssetRef<T> that is in the
		//	   appropriate loading state, and call back to it when it's done loading or failed or whatever.

		Expected<std::shared_ptr<void>> asset = LoadAssetByPath(path);

		if (asset.has_value())
		{
			const auto guid = GetGuidByPath(path.string());
			AssetRef<T> ref(guid, static_pointer_cast<T>(asset.value()));
			AssetRefCallbackFn callback = [this](IAssetRef& ref)
				{
					RegisterAssetChangeCallback(ref);
				};


			return ref;
		}

		return Unexpected { asset.error() };
	}

	template <typename T>
	std::future<Expected<AssetRef<T>>> AssetDatabase::LoadAssetRefByPathAsync(const std::filesystem::path& path)
	{
		return std::async(std::launch::async, [this, path]() -> Expected<AssetRef<T>>
			{
				Expected<std::shared_ptr<void>> loadedAssetPtr = LoadAssetByPath(path);
				if (loadedAssetPtr.has_value())
				{
					const auto guid = GetGuidByPath(path.string());
					if (!guid.has_value())
					{
						return Unexpected{ guid.error() };
					}

					return Expected<AssetRef<T>>({ guid.value(), std::static_pointer_cast<T>(loadedAssetPtr.value()) });
				}

				return Unexpected{ loadedAssetPtr.error() };
			});
	}

	/// <summary>
	/// Releases the asset held by the given AssetRef. This will decrement the ref count of the asset,
	/// and if the ref count reaches zero, the asset will be unloaded from memory. Either way, the 
	/// AssetRef's pointer will be released and set to nullptr.
	/// </summary>
	/// <typeparam name="T"></typeparam>
	/// <param name="assetRef"></param>
	/// <returns>Whether the asset was unloaded from memory as the result of this release.</returns>
	template <typename T>
	bool AssetDatabase::ReleaseAsset(AssetRef<T>& assetRef)
	{
		if (assetRef.Ptr())
		{
			assetRef.Assign(nullptr);
			return ReleaseAsset(assetRef.Guid());
		}

		return false;
	}

} // namespace Engine
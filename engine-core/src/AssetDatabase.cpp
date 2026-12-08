module;

#include <cassert>
#include "engine_core_api.h"
#include "LoggerMacros.h"

module AssetDatabase;

#if defined ( __INTELLISENSE__ )
#include "AssetDatabase.ixx"
#include "ComponentStorage.ixx"
#include "DataFile.ixx"
#include "Logger.ixx"
#include "Serialization.ixx"
#include "Utility.ixx"
#else
import DataFile;
import Logger;
import Serialization;
import Utility;

import std;
#endif

namespace Engine
{
	struct AssetDatabase_Impl
	{
		AssetDatabase_Impl()
		{
			for (const auto& [extension, type] : {
					std::make_pair(std::string {".scene"}, Engine::AssetType::Scene),		// TODO
					std::make_pair(std::string {".fbx"}, Engine::AssetType::StaticMesh),	// TODO
					std::make_pair(std::string {".png"}, Engine::AssetType::Texture),
					std::make_pair(std::string {".jpg"}, Engine::AssetType::Texture),
					// TODO
				})
			{
				assetTypesByExtension.emplace(extension, type);
				assetExtensionsByType.emplace(type, extension);
			}
		}

		std::unordered_map<Engine::GUID, std::string> pathsByGuid;
		std::unordered_map<std::string, Engine::GUID> guidsByPath;
		std::unordered_map<std::string, Engine::AssetType> assetTypesByExtension;
		std::unordered_map<Engine::AssetType, std::string> assetExtensionsByType;

		Engine::Expected<void> RegisterAssetLoader(const std::string& extension, AssetLoaderFn loaderFn);
		Engine::Expected<void> RegisterAssetSaver(const std::string& extension, AssetSaverFn saverFn);
		Engine::Expected<void> RegisterAssetCreator(const std::string& extension, AssetCreatorFn creatorFn);

		Engine::Expected<AssetRecord> LoadAsset(const Engine::GUID guid);
		Engine::Expected<AssetRecord> LoadAsset(const std::string_view path);

		Engine::Expected<void> SaveAsset(const Engine::GUID guid);

		Engine::Expected<void> CreateNewAsset(const std::string_view path, AssetType assetType);

		bool IsAssetLoaded(const Engine::GUID guid) const;
		bool ReleaseAsset(const Engine::GUID guid);

		Engine::Expected<AssetRecord> DoLoadAssetFromPath(const std::string_view path);

	private:
		//std::unordered_map<Engine::GUID, std::weak_ptr<void>> _loadedAssetsByGUID;
		std::unordered_map<Engine::GUID, WeakAssetRecord> _loadedAssetsByGUID;

		std::unordered_map<std::string, AssetLoaderFn> _loaderFunctionsByExtension;
		std::unordered_map<std::string, AssetSaverFn> _saverFunctionsByExtension;
		std::unordered_map<std::string, AssetCreatorFn> _creatorFunctionsByExtension;
	};

	bool AssetDatabase::IsAssetLoaded(const Engine::GUID guid) const
	{
		return _impl->IsAssetLoaded(guid);
	}

	Expected<AssetRecord> AssetDatabase::LoadAssetByGuid(const Engine::GUID guid)
	{
		return _impl->LoadAsset(guid);
	}

	bool AssetDatabase::ReleaseAsset(const Engine::GUID guid)
	{
		return _impl->ReleaseAsset(guid);
	}

	Engine::Expected<Engine::GUID> AssetDatabase::GetGuidByPath(std::string_view path) const
	{
		//TODO can we improve this? do lookup w/o string construction?
		const std::string pathAsString{ path };
		const auto guidByPath = _impl->guidsByPath.find(pathAsString);
		if (guidByPath != _impl->guidsByPath.end())
		{
			return guidByPath->second;
		}
		return Engine::Unexpected({ Engine::ErrorType::NotFound, "Asset not found." });
	}

	Engine::Expected<void> AssetDatabase::RegisterAssetLoader(const std::string& extension,
		AssetLoaderFn loaderFn)
	{
		return _impl->RegisterAssetLoader(extension, loaderFn);
	}

	Engine::Expected<void> AssetDatabase::RegisterAssetSaver(const std::string& extension, AssetSaverFn saverFn)
	{
		return _impl->RegisterAssetSaver(extension, saverFn);
	}

	Engine::Expected<void> AssetDatabase::RegisterAssetCreator(const std::string& extension, AssetCreatorFn creatorFn)
	{
		return _impl->RegisterAssetCreator(extension, creatorFn);
	}

	Expected<AssetRecord> AssetDatabase::LoadAssetByPath(const std::filesystem::path& path)
	{
		return _impl->DoLoadAssetFromPath(path.string());
	}

	AssetDatabase::AssetDatabase()
	{
		_impl = new AssetDatabase_Impl{};

		LOG_INFO("Asset database initialized.");
	}

	AssetDatabase::~AssetDatabase()
	{
		delete _impl;
		_impl = nullptr;
	}

	AssetDatabase::AssetDatabase(AssetDatabase&& other)
	{
		if (other._impl != _impl)
		{
			_impl = other._impl;
			other._impl = nullptr;
		}
	}

	AssetDatabase& AssetDatabase::operator=(AssetDatabase&& other)
	{
		if (other._impl != _impl)
		{
			_impl = other._impl;
			other._impl = nullptr;
		}

		return *this;
	}

	int AssetDatabase::GetAssetCount() const
	{
		assert(_impl->pathsByGuid.size() == _impl->guidsByPath.size() && "AssetDatabase internal size mismatch!");
		return static_cast<int>(_impl->pathsByGuid.size());
	}

	void AssetDatabase::Update(std::span<const Engine::FileChangeEvent> fileChangeEvents)
	{
		namespace fs = std::filesystem;

		// TODO actually implement the rest of this
		for (const auto& event : fileChangeEvents)
		{
			const fs::directory_entry entry{ event.path };
			const auto assetType = IsAssetFile(entry);

			if (assetType == AssetType::Undefined)
			{
				continue;
			}

			const std::string pathAsString = Engine::WideToUtf8(event.path);

			switch (event.type)
			{

			case Engine::FileChangeType::Added:
			{
				LOG_INFO("File added: {}", pathAsString);
				const auto assetAdd = TryAddNewAsset(entry, assetType);
				if (assetAdd.has_value())
				{
					LOG_INFO("Successfully added new asset: {}", pathAsString);
				}
				else
				{
					LOG_ERROR("Failed to add new asset: {}, {}", pathAsString, assetAdd.error().message);
				}
				break;
			}

			case Engine::FileChangeType::Modified:
				LOG_INFO("File modified: {}", pathAsString);

				// OK, so what should we do here?
				// Use cases.
				// 1.) An asset is not loaded -> we don't need to care; when it's loaded, it will be loaded
				// from disk, so that will be the latest version, jolly good.
				//
				// 2.) An asset is loaded. This means that there are shared_ptrs pointing to its loaded form.
				// If we reload it, those shared_ptrs will still point to the old version, which is not necessarily
				// a bad thing, but probably also not what we want. So we should probably notify all those holding
				// a shared_ptr to the asset that they should reload it. But at the moment, we don't have a reference
				// to all the AssetRefs that are pointing to the asset; and there can also be shared_ptrs created
				// independent of the AssetRef. So, what should we do?
				//
				//		We could keep track of all the AssetRefs that we create; and whenever they get copied,
				//		their copy ctor could make sure that they will also be tracked. How exactly?
				//		
				//		It's a bit tricky, because I want AssetRefs to be freely copyable, a cheap wrapper around
				//		a shared_ptr. One thing we could do is to have a static map of all AssetRefs; but that feels
				//		heavy and not very good, and static which is always, yuck. What would be better is something
				// 		like: when AssetDB creates an AssetRef, it gives it a pointer to the AssetDb. In the editor,
				//		the AssetRef registers with the assetDB a callback that points to _it_, so that when the
				//		asset is modified, the assetDB can call the callback, which should notify the assetRef to
				//		reload. Maybe needs more thinking.
				//
				//		Hang on. So, the AssetRef is basically a wrapper around a shared_ptr. What if reloading the
				//		asset were to overwrite the data the shared_ptr is pointing to? ... thinking. That could
				//		invalidate anyone that's pointing to the asset in a non-owning way, though.
				//
				//		So something like:
				//		- AssetRef ctor takes AssetDatabase&
				//		- AssetRef registers with AssetDatabase that it is interested in asset X:
				//				assetDb.RegisterAssetRefForAsset(guid, this);
				//		- AssetDatabase keeps a map of guid -> list of AssetRefs that are interested in this asset
				//		- AssetDatabase::Update() checks if the asset is loaded, and if so, calls a method on all the
				//		  AssetRefs that are registered for this asset, telling them to reload the asset....?
				//		- AssetRef reloads the asset, and updates its shared_ptr to point to the new asset data.
				//			(first, assetRef can notify anyone interested in _it_, that it is about to reload, so they can
				//			prepare for that, and then after reloading, notify them again that it has reloaded)
				//		- AssetRef unregisters itself from the AssetDatabase when it is destroyed.
				//		- AssetDatabase unregisters the AssetRef when it is destroyed, or when the asset is removed from the database.
				//		- When an AssetRef is copied, the copy also registers with the AssetDB
				//		- When an AssetRef is moved, the moved-from AssetRef unregisters from the AssetDB, and the moved-to AssetRef registers with the AssetDB.
				//		- When an AssetRef is assigned to, the old AssetRef unregisters from the AssetDB, and the new AssetRef registers with the AssetDB.
				//		- OK, let's do this, and test by modifying a scene file while the editor is running. Expected workflow:
				//			- Open scene in editor
				//			- Modify scene file in external editor
				//			- Editor detects file change, and asks if it should reload the scene
				//				- In order for this to happen, the new version of the asset must be loadable. So if the asset is broken
				//				  and cannot be loaded, the editor should not ask to reload it, but instead show an error message, and
				//				  existing assetRefs should still point to the old version of the asset.
				//			- If yes, the scene is reloaded, and the editor updates its view of the scene.
				break;

			case Engine::FileChangeType::Removed:
			{
				LOG_INFO("File removed: {}", pathAsString);
				const auto assetRemoval = TryRemoveAsset(entry, assetType);
				if (assetRemoval.has_value())
				{
					LOG_INFO("Successfully removed asset: {}", pathAsString);
				}
				else
				{
					LOG_ERROR("Failed to remove asset: {}, {}", pathAsString, assetRemoval.error().message);
				}
				break;
			}

			case Engine::FileChangeType::Renamed:
			{
				const auto oldEntryString = Engine::WideToUtf8(event.oldPath);
				LOG_INFO("File renamed: from {} to {}", oldEntryString, pathAsString);
				const fs::directory_entry oldEntry { event.oldPath };
				const auto assetRename = TryRenameAsset(entry, oldEntry, assetType);
				if (assetRename.has_value())
				{
					LOG_INFO("Successfully renamed asset: {} -> {}", oldEntryString, pathAsString);
				}
				else
				{
					LOG_ERROR("Failed to rename asset: {} -> {}, {}", oldEntryString, pathAsString, assetRename.error().message);
				}
				break;
			}

			}
		}
	}

	const std::unordered_map<std::string, Engine::GUID>& AssetDatabase::GetAssetGUIDsByPath() const
	{
		return _impl->guidsByPath;
	}

	Engine::Expected<void> AssetDatabase::SaveAsset(Engine::GUID guid)
	{
		return _impl->SaveAsset(guid);
	}

	Engine::Expected<void> AssetDatabase::TryRenameAsset(const std::filesystem::directory_entry& entry,
		const std::filesystem::directory_entry& oldEntry,
		AssetType assetType)
	{
		namespace fs = std::filesystem;

		assert(assetType != AssetType::Undefined && "Invalid asset type.");

		const auto oldGuidByPath = _impl->guidsByPath.find(oldEntry.path().string());
		const auto oldGuid = (oldGuidByPath != _impl->guidsByPath.end()) 
			? oldGuidByPath->second 
			: Engine::GUID::Invalid();

		const auto newGuidByPath = _impl->guidsByPath.find(entry.path().string());
		const auto newGuid = (newGuidByPath != _impl->guidsByPath.end())
			? newGuidByPath->second
			: Engine::GUID::Invalid();

		fs::path oldMetaFilePath{};
		bool doesOldMetaFileExist = DoesMetaFileExist(oldEntry, oldMetaFilePath);

		fs::path newMetaFilePath{};
		bool doesNewMetaFileExist = DoesMetaFileExist(entry, newMetaFilePath);

		if (oldGuid.IsValid() && !newGuid.IsValid())
		{
			if (doesNewMetaFileExist)
			{
				LOG_ERROR("Asset rename error: new meta file already exists: {}", newMetaFilePath.string());
				return Engine::Unexpected({ Engine::ErrorType::File, "Asset rename error: new meta file already exists." });
			}

			// Asset was renamed, update the database
			LOG_INFO("Asset renamed: {} -> {}", oldEntry.path().string(), entry.path().string());

			_impl->guidsByPath.erase(oldGuidByPath);
			_impl->guidsByPath.emplace(entry.path().string(), oldGuid);
			_impl->pathsByGuid[oldGuid] = entry.path().string();

			CreateAssetMetaFile(assetType, newMetaFilePath, oldGuid);

			if (doesOldMetaFileExist)
			{
				LOG_INFO("Removing associated meta file");
				fs::remove(oldMetaFilePath);
			}
		}
		else if (!oldGuid.IsValid() && newGuid.IsValid())
		{
			// Asset was renamed to an existing asset, update the database
			LOG_INFO("Asset renamed to existing asset: {} -> {}", oldEntry.path().string(), entry.path().string());
			return Engine::Unexpected({ Engine::ErrorType::File, "Asset renamed to existing asset." });
		}
		else if (oldGuid.IsValid() && newGuid.IsValid() && oldGuid != newGuid)
		{
			LOG_ERROR("Asset rename conflict: {} -> {} (GUIDs: {} -> {})", oldEntry.path().string(), entry.path().string(), oldGuid, newGuid);
			return Engine::Unexpected({ Engine::ErrorType::File, "Asset rename conflict." });
		}
		else
		{
			LOG_ERROR("Asset rename error: {} -> {} (GUIDs: {} -> {})", oldEntry.path().string(), entry.path().string(), oldGuid, newGuid);
			return Engine::Unexpected({ Engine::ErrorType::File, "Asset rename error." });
		}

		return {};
	}

	Engine::Expected<void> AssetDatabase::TryRemoveAsset(const std::filesystem::directory_entry& entry, AssetType assetType)
	{
		namespace fs = std::filesystem;

		assert(assetType != AssetType::Undefined && "Invalid asset type.");

		const std::string assetPath = entry.path().string();
		const auto guidByPath = _impl->guidsByPath.find(assetPath);

		fs::path metaFilePath{};
		bool doesMetaFileExist = DoesMetaFileExist(entry, metaFilePath);
		if (doesMetaFileExist)
		{
			LOG_INFO("Removing associated meta file");
			fs::remove(metaFilePath);
		}

		if (guidByPath == _impl->guidsByPath.end())
		{
			LOG_INFO("Asset not in database: {} ({})", assetPath, AssetTypeToString(assetType));
			return {};
		}

		const Engine::GUID guid = guidByPath->second;
		const auto pathByGuid = _impl->pathsByGuid.find(guid);
		if (pathByGuid == _impl->pathsByGuid.end())
		{
			LOG_ERROR("Asset guid exists in guidsByPath but not in pathsByGuid: {} ({}) -> {}", assetPath, AssetTypeToString(assetType), guid);
			return Engine::Unexpected({ Engine::ErrorType::File, "Asset guid exists in guidsByPath but not in pathsByGuid." });
		}

		LOG_INFO("Asset removed from database: {} ({}) -> {}", assetPath, AssetTypeToString(assetType), guid);
		_impl->pathsByGuid.erase(pathByGuid);
		_impl->guidsByPath.erase(guidByPath);

		return {};
	}

	Engine::Expected<Engine::GUID> AssetDatabase::CreateNewAsset(const std::filesystem::path& path,
		AssetType assetType,
		std::optional<Engine::GUID> guid)
	{
		namespace fs = std::filesystem;
		assert(assetType != AssetType::Undefined && "Invalid asset type.");

		const std::string assetPath = path.string();
		const auto guidByPath = _impl->guidsByPath.find(assetPath);
		if (guidByPath != _impl->guidsByPath.end())
		{
			LOG_ERROR("Asset already in database: {} ({}) -> {}", assetPath, AssetTypeToString(assetType), guidByPath->second);
			return Engine::Unexpected({ Engine::ErrorType::File, "Asset already in database." });
		}

		// If the guid is provided, let's create one; and make sure that the DB already associates
		// the new asset with the guid.
		
		Engine::GUID newGuid = guid.value_or(Engine::GUID{});

		_impl->pathsByGuid.emplace(newGuid, assetPath);
		_impl->guidsByPath.emplace(assetPath, newGuid);

		// Now try to create the new asset. If that fails, remove the
		// added entries from the database.

		const auto assetCreationResult = _impl->CreateNewAsset(assetPath, assetType);

		if (!assetCreationResult.has_value())
		{
			_impl->pathsByGuid.erase(newGuid);
			_impl->guidsByPath.erase(assetPath);

			return Engine::Unexpected(assetCreationResult.error());
		}

		LOG_INFO("New asset created: {} ({}) -> {}", assetPath, AssetTypeToString(assetType), newGuid);

		return newGuid;
	}

	Engine::Expected<void> AssetDatabase_Impl::CreateNewAsset(std::string_view assetPath, AssetType assetType)
	{
		if (assetType == AssetType::Undefined)
		{
			return Engine::Unexpected({ Engine::ErrorType::Undefined, "Invalid asset type." });
		}

		const auto extension = assetExtensionsByType.find(assetType);
		if (extension == assetExtensionsByType.end())
		{
			return Engine::Unexpected({ Engine::ErrorType::Undefined, "No extension registered for this asset type." });
		}

		const auto creatorFunction = _creatorFunctionsByExtension.find(extension->second);
		if (creatorFunction == _creatorFunctionsByExtension.end())
		{
			return Engine::Unexpected({ Engine::ErrorType::Undefined, "No creator function registered for this asset type." });
		}

		const auto newAssetPtr = creatorFunction->second();
		if (!newAssetPtr.has_value())
		{
			return Engine::Unexpected(newAssetPtr.error());
		}

		const auto saverFunction = _saverFunctionsByExtension.find(extension->second);
		if (saverFunction == _saverFunctionsByExtension.end())
		{
			return Engine::Unexpected({ Engine::ErrorType::Undefined, "No saver function registered for this asset type." });
		}

		return saverFunction->second(assetPath, newAssetPtr.value());
	}

	Engine::Expected<void> AssetDatabase::TryAddNewAsset(const std::filesystem::directory_entry& entry, AssetType assetType)
	{
		namespace fs = std::filesystem;

		assert(assetType != AssetType::Undefined && "Invalid asset type.");

		// 1. Check if the asset path is already associated with a guid.
		const std::string assetPath = entry.path().string();
		const auto guidByPath = _impl->guidsByPath.find(assetPath);
		fs::path metaFilePath{};
		bool doesMetaFileExist = DoesMetaFileExist(entry, metaFilePath);

		if (guidByPath != _impl->guidsByPath.end())
		{
			Engine::GUID guid = guidByPath->second;

			if (doesMetaFileExist)
			{
				Engine::GUID serializedGuid = Engine::GUID::Invalid();
				Engine::AssetType serializedAssetType{ Engine::AssetType::Undefined };

				if (!TryExtractGuidAndAssetTypeFromMetaFile(metaFilePath, serializedGuid, serializedAssetType))
				{
					// asset meta file looks broken, not sure how to handle this.
					return Engine::Unexpected({ Engine::ErrorType::File, "Asset meta file looks broken." });
				}
				else
				{
					if (serializedGuid != guid)
					{
						// asset meta file has a different guid than the one we have in the database, not sure how to handle this.
						// let's not destructively handle this for now, just log and error
						return Engine::Unexpected({ Engine::ErrorType::File, "Asset meta file has a different guid than the one we have in the database." });
					}
				}

				// Let's check if the path is also correct, maybe it was moved.
				const auto pathByGuid = _impl->pathsByGuid.find(guid);
				if (pathByGuid == _impl->pathsByGuid.end() || pathByGuid->second != assetPath)
				{
					// This should never happen, but let's handle it gracefully.
					return Engine::Unexpected({ Engine::ErrorType::File, "Asset guid exists in guidsByPath but not in pathsByGuid." });
				}

				LOG_INFO("Meta file exists and looks fine. Asset already in database: {} ({}) -> {}", assetPath, AssetTypeToString(assetType), guid);
				return {};
			}

			// No meta file exists. maybe it was removed?; let's recreate it
			LOG_INFO("Asset already in database, but no meta file exists. Recreating meta file: {} ({}) -> {}", assetPath, AssetTypeToString(assetType), guid);
			CreateAssetMetaFile(assetType, metaFilePath, guid);
			return {};
		}
		// Asset not in database yet, let's add it!

		const auto guid = CreateAssetMetaFile(assetType, metaFilePath);
		const auto existingPath = _impl->pathsByGuid.find(guid);
		if (existingPath != _impl->pathsByGuid.end())
		{
			const auto existingPathAsString = existingPath->first;
			LOG_ERROR("Asset GUID collision. {} and {} share the same GUID.",
				existingPathAsString,
				assetPath);

			return Engine::Unexpected({ Engine::ErrorType::File, "Asset GUID collision." });
		}

		LOG_INFO("Asset file added to database: {} ({}) -> {}", assetPath, AssetTypeToString(assetType), guid);

		_impl->pathsByGuid.emplace(guid, assetPath);
		_impl->guidsByPath.emplace(assetPath, guid);

		return {};
	}

	Engine::Expected<void> AssetDatabase::PopulateFromFolder(const std::filesystem::path& path)
	{
		namespace fs = std::filesystem;

		// 1. Create new std::unordered_maps
		// 2. Populate them
		//		2.1. Gather filters (e.g. partial importing!)
		//		2.2. Scan folders for all sources
		//		2.3. Create .meta files if they don't exist
		//		2.4. Check for GUID clashes
		//		2.5. If GUID clash resolved (or none), add to new maps
		// 3. If everything is OK, replace current _pathsByGuid and _guidsByPath with
		//	  the newly created ones

		// To return an error, use sg like:
		// return Engine::Unexpected{ Engine::Error { Engine::ErrorType::File, "Game DLL not found."} };

		if (!fs::exists(path))
		{
			return Engine::Unexpected{ Engine::Error { Engine::ErrorType::File, "Path not found." } };
		}

		std::unordered_map<GUID, std::string> pathsByGuid;
		std::unordered_map<std::string, GUID> guidsByPath;

		std::error_code errorCode;

		// Range-based for would also work here, but that would not be able to catch
		// errors while iterating the directory, hence the manual for, and it.increment(errorCode),
		// instead of ++it.

		for (auto it = fs::recursive_directory_iterator(path, errorCode); 
			it != fs::recursive_directory_iterator();
			it.increment(errorCode))
		{
			if (errorCode)
			{
				return Engine::Unexpected{ Engine::Error{ Engine::ErrorType::File, std::format("Error while iterating directory: {}", errorCode.message()) } };
			}

			const auto& entry = *it;

			LOG_TRACE("Path: {}", entry.path().string());

			if (DoesMatchFilter(entry))
			{
				const auto assetType = IsAssetFile(entry);
				if (assetType != AssetType::Undefined)
				{
					const std::string assetPath = entry.path().string();
					if (guidsByPath.find(assetPath) != guidsByPath.end())
					{
						LOG_ERROR("Asset path has multiple associated GUIDs. {}", assetPath);
						continue;
					}

					fs::path metaFilePath{};
					Engine::GUID _guid = Engine::GUID::Invalid();

					if (!DoesMetaFileExist(entry, metaFilePath))
					{
						_guid = CreateAssetMetaFile(assetType, metaFilePath);
					}
					else
					{
						LOG_INFO("Meta file exists...");
						Engine::AssetType serializedAssetType{ Engine::AssetType::Undefined };
						if (!TryExtractGuidAndAssetTypeFromMetaFile(metaFilePath, _guid, serializedAssetType))
						{
							LOG_ERROR("Asset meta file looks broken. {}", metaFilePath.string());
							continue;
						}

						LOG_INFO("Meta file has type and GUID");

						if (serializedAssetType != assetType)
						{
							LOG_ERROR("Asset meta file type mismatch. {} actual: {}, expected: {}", assetPath,
								AssetTypeToString(assetType),
								AssetTypeToString(serializedAssetType));
							continue;
						}
					}

					const auto existingPath = pathsByGuid.find(_guid);
					if (existingPath != pathsByGuid.end())
					{
						const auto existingPathAsString = existingPath->first;
						LOG_ERROR("Asset GUID collision. {} and {} share the same GUID.",
							existingPathAsString,
							assetPath);

						continue;
					}

					LOG_INFO("Asset file added to database: {} ({}) -> {}", assetPath, AssetTypeToString(assetType), _guid);

					pathsByGuid.emplace(_guid, assetPath);
					guidsByPath.emplace(assetPath, _guid);
				}
			}
		}

		_impl->pathsByGuid = std::move(pathsByGuid);
		_impl->guidsByPath = std::move(guidsByPath);

		return {};
	}

	std::string AssetDatabase::AssetTypeToString(AssetType t) const
	{
		switch (t)
		{
		case AssetType::Scene:		return "Scene";
		case AssetType::StaticMesh:	return "Static Mesh";
		case AssetType::Texture:	return "Texture";
		}

		return "Undefined";
	}

	bool AssetDatabase::DoesMatchFilter(const std::filesystem::directory_entry& directoryEntry) const
	{
		// TODO
		return true;
	}


	Engine::GUID AssetDatabase::CreateAssetMetaFile(Engine::AssetType assetType,
		const std::filesystem::path& metaFilePath,
		std::optional<Engine::GUID> guid) const
	{
		const Engine::GUID _guid = guid.value_or(Engine::GUID{});

		Engine::DataFile out;

		out["Data"].SetULong(_guid.id, 0);
		out["Data"].SetInt(static_cast<int>(assetType), 1);
		out["Data"].SetString(AssetTypeToString(assetType), 2);

		// TODO other things

		Engine::DataFile::Serialize(out, metaFilePath.string());

		return _guid;
	}

	bool AssetDatabase::TryExtractGuidAndAssetTypeFromMetaFile(const std::filesystem::path& metaFilePath,
		Engine::GUID& _guid,
		Engine::AssetType& type) const
	{
		const auto meta = Engine::DataFile::Deserialize(metaFilePath.string());
		if (meta.has_value())
		{
			const auto& value = meta.value();

			_guid = value["Data"].GetULong();
			type = static_cast<Engine::AssetType>(value["Data"].GetInt(1));

			return true;

		}
		else
		{
			return false;
		}
	}


	AssetType AssetDatabase::IsAssetFile(const std::filesystem::directory_entry& directoryEntry) const
	{
		namespace fs = std::filesystem;

		if (!directoryEntry.is_directory())
		{
			const std::string extensionAsString{ directoryEntry.path().extension().string() };
			const auto typeByExtensionPair = _impl->assetTypesByExtension.find(extensionAsString);
			if (typeByExtensionPair != _impl->assetTypesByExtension.end())
			{
				return (*typeByExtensionPair).second;
			}
		}

		return AssetType::Undefined;
	}

	bool AssetDatabase::DoesMetaFileExist(const std::filesystem::directory_entry& directoryEntry,
		std::filesystem::path& metaFilePath) const
	{
		namespace fs = std::filesystem;

		const fs::path metaExtension{ ".meta" };

		metaFilePath = directoryEntry.path();
		metaFilePath.concat(metaExtension.string());

		LOG_INFO(metaFilePath.string());

		return fs::exists(metaFilePath);
	}

	Engine::Expected<void> AssetDatabase_Impl::RegisterAssetSaver(const std::string& extension, AssetSaverFn saverFn)
	{
		if (_saverFunctionsByExtension.find(extension) != _saverFunctionsByExtension.end())
		{
			return Engine::Unexpected({ Engine::ErrorType::Undefined, "An asset saver is already registered for this extension." });
		}

		_saverFunctionsByExtension[extension] = saverFn;
		return {};
	}

	Engine::Expected<void> AssetDatabase_Impl::RegisterAssetCreator(const std::string& extension, AssetCreatorFn creatorFn)
	{
		if (_creatorFunctionsByExtension.find(extension) != _creatorFunctionsByExtension.end())
		{
			return Engine::Unexpected({ Engine::ErrorType::Undefined, "An asset creator is already registered for this extension." });
		}
		_creatorFunctionsByExtension[extension] = creatorFn;
		return {};
	}

	Engine::Expected<void> AssetDatabase_Impl::RegisterAssetLoader(const std::string& extension,
		AssetLoaderFn loaderFn)
	{
		if (_loaderFunctionsByExtension.find(extension) != _loaderFunctionsByExtension.end())
		{
			return Engine::Unexpected({ Engine::ErrorType::Undefined, "An asset loader is already registered for this extension." });
		}

		_loaderFunctionsByExtension[extension] = loaderFn;
		return {};
	}

	Engine::Expected<void> AssetDatabase_Impl::SaveAsset(const Engine::GUID guid)
	{
		const auto pathIt = pathsByGuid.find(guid);
		if (pathIt == pathsByGuid.end())
		{
			return Engine::Unexpected({ Engine::ErrorType::File, "No path found for the given asset GUID." });
		}
		const auto loadedAssetIt = _loadedAssetsByGUID.find(guid);
		if (loadedAssetIt == _loadedAssetsByGUID.end() || loadedAssetIt->second.assetPtr.expired())
		{
			return Engine::Unexpected({ Engine::ErrorType::File, "No loaded asset found for the given asset GUID." });
		}
		const auto extension = std::filesystem::path(pathIt->second).extension().string();
		const auto saverIt = _saverFunctionsByExtension.find(extension);
		if (saverIt == _saverFunctionsByExtension.end())
		{
			return Engine::Unexpected({ Engine::ErrorType::Undefined, "No saver function registered for this file extension." });
		}
		const auto& saverFn = saverIt->second;
		return saverFn(pathIt->second, loadedAssetIt->second.assetPtr.lock());
	}

	Engine::Expected<AssetRecord> AssetDatabase_Impl::LoadAsset(const Engine::GUID guid)
	{
		// If the asset is already loaded, jolly good, let's return it.
		const auto loadedAssetIt = _loadedAssetsByGUID.find(guid);

		if (loadedAssetIt != _loadedAssetsByGUID.end() && !loadedAssetIt->second.assetPtr.expired())
		{
			return AssetRecord
			{
				loadedAssetIt->second.assetPtr.lock(),
				loadedAssetIt->second.assetState.lock()
			};
		}

		// Otherwise, let's find the path for the asset
		const auto pathIt = pathsByGuid.find(guid);
		if (pathIt == pathsByGuid.end())
		{
			return Engine::Unexpected({ Engine::ErrorType::File, "No path found for the given asset GUID." });
		}

		// ...and load it from there.
		return DoLoadAssetFromPath(pathIt->second);
	}

	// TODO maybe better to use an fs::path& instead of a string view
	Engine::Expected<AssetRecord> AssetDatabase_Impl::LoadAsset(const std::string_view path)
	{
		// Find associated GUID
		const auto loadedGuid = guidsByPath.find(std::string(path));
		Engine::GUID guid{};

		if (loadedGuid == guidsByPath.end())
		{
			return Engine::Unexpected({ Engine::ErrorType::File, "No GUID found for the given asset path." });
		}

		guid = loadedGuid->second;

		// Find already-loaded asset by guid, if present
		auto loadedAssetIt = _loadedAssetsByGUID.find(guid);
		if (loadedAssetIt != _loadedAssetsByGUID.end() && !loadedAssetIt->second.assetPtr.expired())
		{
			return AssetRecord
			{
				loadedAssetIt->second.assetPtr.lock(),
				loadedAssetIt->second.assetState.lock()
			};
		}

		// If not present, load it from disk...
		return DoLoadAssetFromPath(path);
	}

	Engine::Expected<AssetRecord> AssetDatabase_Impl::DoLoadAssetFromPath(const std::string_view path)
	{
		const auto extension = std::filesystem::path(path).extension().string();
		const auto loaderIt = _loaderFunctionsByExtension.find(extension);

		if (loaderIt == _loaderFunctionsByExtension.end())
		{
			return Engine::Unexpected({ Engine::ErrorType::Undefined, "No loader function registered for this file extension." });
		}

		const auto& loaderFn = loaderIt->second;
		const std::shared_ptr<void> loadedAssetPtr = loaderFn(path);
		if (!loadedAssetPtr)
		{	
			return Engine::Unexpected({ Engine::ErrorType::Undefined, "Failed to load asset." });
		}

		const auto guidIt = guidsByPath.find(std::string(path));
		if (guidIt == guidsByPath.end())
		{
			return Engine::Unexpected({ Engine::ErrorType::File, "No GUID found for the given asset path." });
		}

		const Engine::GUID guid = guidIt->second;

		WeakAssetRecord record
		{
			loadedAssetPtr,
			std::make_shared<AssetState>(AssetLoadingState::Loaded)
		};

		_loadedAssetsByGUID.insert_or_assign(guid, record);

		return AssetRecord{
			loadedAssetPtr,
			record.assetState.lock()
		};
	}

	bool AssetDatabase_Impl::IsAssetLoaded(const Engine::GUID guid) const
	{
		const auto loadedAssetIt = _loadedAssetsByGUID.find(guid);
		return loadedAssetIt != _loadedAssetsByGUID.end() && !loadedAssetIt->second.assetPtr.expired();
	}

	bool AssetDatabase_Impl::ReleaseAsset(const Engine::GUID guid)
	{
		const auto loadedAssetIt = _loadedAssetsByGUID.find(guid);

		if (loadedAssetIt != _loadedAssetsByGUID.end() && loadedAssetIt->second.assetPtr.expired())
		{
			_loadedAssetsByGUID.erase(loadedAssetIt);
			return true;
		}

		return false;
	}

} // namespace Engine
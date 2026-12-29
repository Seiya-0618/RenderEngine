#include "Resource/ResourceManager.h"
#include "Resource/FileUtil.h"
#include <iostream>
#include <DirectXTex.h>







std::wstring GetFileNameFromPath(const std::wstring& path)
{
	size_t lastSlash = path.find_last_of(L"\\/");
	if (lastSlash != std::wstring::npos)
	{
		return path.substr(lastSlash + 1);
	}
	return path;
}

bool JudgeTextureType(
	const aiMaterial& material,
	std::initializer_list<aiTextureType> types,
	aiString& texturePath)
{
	for (aiTextureType type : types)
	{
		if (material.GetTextureCount(type) > 0 &&
	        material.GetTexture(type, 0, &texturePath)  == AI_SUCCESS)
			{
				return true;
			}
	}
	return false;
}

ResourceManager::ResourceManager(ID3D12Device* device, ID3D12DescriptorHeap* heap, ID3D12CommandQueue* queue, Scene* scene, const RenderConfig& config)
	:m_pDevice(device),
	m_pSrvHeap(heap),
	m_pCommandQueue(queue),
	m_pScene(scene),
	m_config(config)
{
	HRESULT hr = m_pDevice->CreateCommandAllocator(
		D3D12_COMMAND_LIST_TYPE_DIRECT,
		IID_PPV_ARGS(m_pCommandAllocator.GetAddressOf())
	);
	if (FAILED(hr))
	{
		std::cout << "Failed to create command allocator for ResourceManager." << std::endl;
	}
	hr = m_pDevice->CreateCommandList(
		0,
		D3D12_COMMAND_LIST_TYPE_DIRECT,
		m_pCommandAllocator.Get(),
		nullptr,
		IID_PPV_ARGS(m_pCommandList.GetAddressOf())
		);
	if (FAILED(hr))
	{
		std::cout << "Failed to create command list for ResourceManager." << std::endl;
	}
}

ResourceManager::~ResourceManager()
{
	ClearResources();
}

Object* ResourceManager::LoadModel(const wchar_t* filepath)
{
	std::wstring filename = GetFileNameFromPath(filepath);
	std::wstring modelDir = L"res\\SampleModels";
	std::wstring modelPath = modelDir + L"\\" + filename;
	std::wstring extension = filename.substr(filename.find_last_of(L".") + 1);
	std::wstring fullpath;
	if (!ResolveAssetPath(modelPath.c_str(), fullpath))
	{
		std::wcout << "Failed to find model file: " << modelPath.c_str() << std::endl;
		return nullptr;
	}
	if (extension == L"obj")
	{
		return LoadObjModel(fullpath.c_str());
	}
	else if (extension == L"glb")
	{
		return LoadGlbModel(fullpath.c_str());
	}
	else
	{
		std::wcout << "Unsupported model extension: " << extension << std::endl;
		return nullptr;
	}
}

Object* ResourceManager::LoadObjModel(const wchar_t* filepath)
{

	std::wstring fullpath = filepath;
	std::string path = ToUTF8(fullpath.c_str());
	
	Assimp::Importer importer;
	int flag = 0;
	flag |= aiProcess_Triangulate;
	flag |= aiProcess_CalcTangentSpace;
	flag |= aiProcess_GenSmoothNormals;
	flag |= aiProcess_GenUVCoords;
	flag |= aiProcess_RemoveRedundantMaterials;
	flag |= aiProcess_OptimizeMeshes;

	std::cout << "Loading model from: " << path.c_str() << std::endl;

	const aiScene* pScene = importer.ReadFile(path.c_str(), flag);
	if (pScene == nullptr)
	{
		std::cout << "Failed to load model(pScene is Null)" << importer.GetErrorString() << std::endl;
		return nullptr;
	}

	Object* rootObject = new Object();
	rootObject->isRoot = true;
	m_pScene->addObject(rootObject);

	size_t meshCount = pScene->mNumMeshes;
	std::vector<Mesh> meshes(meshCount);
	for (size_t i = 0; i < meshCount; ++i)
	{
		const aiMesh* pMesh = pScene->mMeshes[i];
		size_t vertexCount = pMesh->mNumVertices;
		for (size_t j = 0; j < vertexCount; ++j)
		{
			Vertex vertex;
			vertex.position = { pMesh->mVertices[j].x, pMesh->mVertices[j].y, pMesh->mVertices[j].z };
			if (pMesh->mTextureCoords[0]) {
				vertex.uv = { pMesh->mTextureCoords[0][j].x,1.0f - pMesh->mTextureCoords[0][j].y };
			}
			else {
				vertex.uv = { 0.0f, 0.0f };
			}
			if (pMesh->mNormals) {
				vertex.normal = { pMesh->mNormals[j].x, pMesh->mNormals[j].y, pMesh->mNormals[j].z };
			}
			else {
				vertex.normal = { 0.0f, 0.0f, 0.0f };
			}
			if (pMesh->mTangents) {
				vertex.tangent = { pMesh->mTangents[j].x, pMesh->mTangents[j].y, pMesh->mTangents[j].z };
			}
			else {
				vertex.tangent = { 0.0f, 0.0f, 0.0f };
			}
			meshes[i].vertices.push_back(vertex);
		}
		size_t faceCount = pMesh->mNumFaces;
		for (size_t j = 0; j < faceCount; ++j)
		{
			aiFace face = pMesh->mFaces[j];
			if (face.mNumIndices != 3)
			{
				std::cout << "Non-triangulated face detected. Skipping." << std::endl;
				continue;
			}
			meshes[i].indices.push_back(face.mIndices[0]);
			meshes[i].indices.push_back(face.mIndices[1]);
			meshes[i].indices.push_back(face.mIndices[2]);
		}
		Object* meshObject = new Object();
		meshObject->AddMesh(meshes[i], m_pDevice);
		meshObject->isRoot = false;

		unsigned int materialIndex = pMesh->mMaterialIndex;
		if (materialIndex < pScene->mNumMaterials)
		{
			const aiMaterial* material = pScene->mMaterials[materialIndex];
			aiString texturePath;
			if (material->GetTexture(aiTextureType_DIFFUSE, 0, &texturePath) == AI_SUCCESS)
			{
				std::string texPath_str = texturePath.C_Str();
				std::wstring texturePathW(texPath_str.begin(), texPath_str.end());
				Texture* texture = LoadTexture(texturePathW.c_str());
				if (texture == nullptr)
				{
					std::cout << "Failed to load texture: " << texturePath.C_Str() << std::endl;
				}
				else
				{
					std::wstring textureFilename = GetFileNameFromPath(texturePathW);
					meshObject->SetTextureName(textureFilename);
				}
			}
			else
			{
				std::cout << "No diffuse texture found for material index: " << materialIndex << std::endl;
				meshObject->SetTextureName(L"Fallback_Diffuse");
			}
			DXMaterial newMat(PipelineKey::BasicLighting, meshObject->GetTextureName());
			// Load Normal Map
			aiString normalPath;
			if (material->GetTexture(aiTextureType_NORMALS, 0, &normalPath) == AI_SUCCESS)
			{
				std::string normalPath_str = normalPath.C_Str();
				std::wstring normalPathW(normalPath_str.begin(), normalPath_str.end());
				Texture* normalmap = LoadTexture(normalPathW.c_str());
				if (normalmap == nullptr)
				{
					std::cout << "Failed to load normalMap: " << normalPath.C_Str() << std::endl;
				}
				else
				{
					std::wstring normalmapname = GetFileNameFromPath(normalPathW);
					newMat.NormalMapName = normalmapname;
				}
			}
			if (!CreateMaterialDescriptorTable(&newMat))
			{
				std::cout << "Failed to create material" << std::endl;
				return nullptr;
			}
			uint32_t materialID = m_pScene->AddMaterial(std::make_unique<DXMaterial>(newMat));
			meshObject->materialIndex = materialID;
				
		}
		m_pScene->addObject(meshObject);
		DXMaterial* mat = m_pScene->GetMaterial(meshObject->materialIndex);
		mat->InheritedObjectIDs.push_back(meshObject->objectID);
		rootObject->AddChild(meshObject);
	}

	UploadLoadedTextures();

	std::cout << "model loaded: " << path.c_str() << std::endl;
	std::unique_ptr<LoadedModel> loadedModel = std::make_unique<LoadedModel>();
	loadedModel->meshes = meshes;
	loadedModel->filepath = filepath;
	m_loadedModels[filepath] = std::move(loadedModel);
	return rootObject;
}

Object* ResourceManager::LoadGlbModel(const wchar_t* filepath)
{
	std::wstring fullpath = filepath;
	std::string path = ToUTF8(fullpath.c_str());
	
	Assimp::Importer importer;
	int flag = 0;
	flag |= aiProcess_Triangulate;
	flag |= aiProcess_CalcTangentSpace;
	flag |= aiProcess_GenSmoothNormals;
	flag |= aiProcess_RemoveRedundantMaterials;
	flag |= aiProcess_OptimizeMeshes;
	flag |= aiProcess_PreTransformVertices;

	std::cout << "Loading model from: " << path.c_str() << std::endl;

	const aiScene* pScene = importer.ReadFile(path.c_str(), flag);
	if (pScene == nullptr)
	{
		std::cout << "Failed to load model(pScene is Null)" << importer.GetErrorString() << std::endl;
		return nullptr;
	}

	Object* rootObject = new Object();
	rootObject->isRoot = true;
	m_pScene->addObject(rootObject);

	size_t meshCount = pScene->mNumMeshes;
	std::vector<Mesh> meshes(meshCount);
	for (size_t i = 0; i < meshCount; ++i)
	{
		const aiMesh* pMesh = pScene->mMeshes[i];
		size_t vertexCount = pMesh->mNumVertices;
		for (size_t j = 0; j < vertexCount; ++j)
		{
			Vertex vertex;
			vertex.position = { pMesh->mVertices[j].x, pMesh->mVertices[j].y, pMesh->mVertices[j].z };
			if (pMesh->mTextureCoords[0]) {
				vertex.uv = { pMesh->mTextureCoords[0][j].x,1.0f - pMesh->mTextureCoords[0][j].y };
			}
			else {
				vertex.uv = { 0.0f, 0.0f };
			}
			if (pMesh->mNormals) {
				vertex.normal = { pMesh->mNormals[j].x, pMesh->mNormals[j].y, pMesh->mNormals[j].z };
			}
			else {
				vertex.normal = { 0.0f, 0.0f, 0.0f };
			}
			if (pMesh->mTangents) {
				vertex.tangent = { pMesh->mTangents[j].x, pMesh->mTangents[j].y, pMesh->mTangents[j].z };
			}
			else {
				vertex.tangent = { 0.0f, 0.0f, 0.0f };
			}
			meshes[i].vertices.push_back(vertex);
		}
		size_t faceCount = pMesh->mNumFaces;
		for (size_t j = 0; j < faceCount; ++j)
		{
			aiFace face = pMesh->mFaces[j];
			if (face.mNumIndices != 3)
			{
				std::cout << "Non-triangulated face detected. Skipping." << std::endl;
				continue;
			}
			meshes[i].indices.push_back(face.mIndices[0]);
			meshes[i].indices.push_back(face.mIndices[1]);
			meshes[i].indices.push_back(face.mIndices[2]);
		}
		Object* meshObject = new Object();
		meshObject->AddMesh(meshes[i], m_pDevice);
		meshObject->isRoot = false;
		std::vector<std::wstring> textureNames;

		unsigned int materialIndex = pMesh->mMaterialIndex;
		if (materialIndex < pScene->mNumMaterials)
		{
			const aiMaterial* material = pScene->mMaterials[materialIndex];
			aiString texturePath;
			if (JudgeTextureType(*material,
			    {  aiTextureType_BASE_COLOR,
				   aiTextureType_DIFFUSE,
				   aiTextureType_EMISSIVE
			    },
				texturePath))
			{
				std::string texPath_str = texturePath.C_Str();
				std::wstring texturePathW(texPath_str.begin(), texPath_str.end());
				std::wstring textureKey = GetFileNameFromPath(texturePathW);
				textureNames.push_back(textureKey);
				const aiTexture* aiTex = pScene->GetEmbeddedTexture(texturePath.C_Str());
				if (aiTex != nullptr)
				{
					Texture* texture = LoadGlbTexture(textureKey.c_str(), aiTex);
					if (texture != nullptr)
					{
						meshObject->SetTextureName(textureKey);
					}
					else
					{
						std::cout << "Failed to load texture: " << texturePath.C_Str() << std::endl;
						meshObject->SetTextureName(L"Fallback_Diffuse");
					}
				}
				else
				{
					std::cout << "Embedded texture not found: " << texturePath.C_Str() << std::endl;
					meshObject->SetTextureName(L"Fallback_Diffuse");
				}
			}
			else
			{
				std::cout << "No diffuse texture found for material index: " << materialIndex << std::endl;
				meshObject->SetTextureName(L"Fallback_Diffuse");
			}
			DXMaterial newMat(PipelineKey::BasicLighting, meshObject->GetTextureName());
			// Load Normal Map
			aiString normalPath;
			if (material->GetTexture(aiTextureType_NORMALS, 0, &normalPath) == AI_SUCCESS)
			{
				std::string normalPath_str = normalPath.C_Str();
				std::wstring normalPathW(normalPath_str.begin(), normalPath_str.end());
				std::wstring normalKey = GetFileNameFromPath(normalPathW);
				const aiTexture* aiNormal = pScene->GetEmbeddedTexture(normalPath.C_Str());
				Texture* normalmap = LoadGlbTexture(normalKey.c_str(), aiNormal);
				if (normalmap == nullptr)
				{
					std::cout << "Failed to load normalMap: " << normalPath.C_Str() << std::endl;
				}
				else
				{
					newMat.NormalMapName = normalKey;
				}
			}
			// Load Metallic Roughness map
			aiString MRMapPath;
			if (material->GetTexture(aiTextureType_GLTF_METALLIC_ROUGHNESS, 0, &MRMapPath) == AI_SUCCESS)
			{
				std::string MRMapPath_str = MRMapPath.C_Str();
				std::wstring MRMapPathW(MRMapPath_str.begin(), MRMapPath_str.end());
				std::wstring MRMapKey = GetFileNameFromPath(MRMapPathW);
				const aiTexture* aiMRMap = pScene->GetEmbeddedTexture(MRMapPath.C_Str());
				Texture* MRMap = LoadGlbTexture(MRMapKey.c_str(), aiMRMap);
				if (MRMap == nullptr)
				{
					std::cout << "Failed to load metallic roughness map: " << MRMapPath.C_Str() << std::endl;
				}
				else
				{
					newMat.MRMapName = MRMapKey;
				}

			}
			if (!CreateMaterialDescriptorTable(&newMat))
			{
				std::cout << "Failed to create material" << std::endl;
				return nullptr;
			}
			uint32_t materialID = m_pScene->AddMaterial(std::make_unique<DXMaterial>(newMat));
			meshObject->materialIndex = materialID;
				
		}

		m_pScene->addObject(meshObject);
		DXMaterial* mat = m_pScene->GetMaterial(meshObject->materialIndex);
		mat->InheritedObjectIDs.push_back(meshObject->objectID);
		rootObject->AddChild(meshObject);
	}
	UploadLoadedTextures();

	std::cout << "model loaded: " << path.c_str() << std::endl;
	std::unique_ptr<LoadedModel> loadedModel = std::make_unique<LoadedModel>();
	loadedModel->meshes = meshes;
	loadedModel->filepath = filepath;
	m_loadedModels[filepath] = std::move(loadedModel);
	return rootObject;
}

Texture* ResourceManager::LoadTexture(const wchar_t* filepath)
{

	std::wstring filename = GetFileNameFromPath(filepath);
	std::wstring texturedir = std::wstring(TEXTURE_DIRECTORY);
	std::wstring texturepath = texturedir + L"\\" + filename;
	std::wstring fullpath;

	Texture* existingTex = m_pScene->GetTexture(filename);
	if (existingTex != nullptr)
	{
		std::wcout << "Texture already loaded: " << filename.c_str() << std::endl;
		return existingTex;
	}

	if (!ResolveAssetPath(texturepath.c_str(), fullpath))
	{
		std::wcout << L"Failed to find texture file: " << texturepath.c_str() << std::endl;
		return nullptr;
	}

	DirectX::TexMetadata metadata = {};
	DirectX::ScratchImage image = {};
	HRESULT hr = DirectX::LoadFromWICFile(
		fullpath.c_str(),
		DirectX::WIC_FLAGS_NONE,
		&metadata,
		image);
	if (FAILED(hr))
	{
		std::wcout << "Failed to load texture file: " << texturepath.c_str() << std::endl;
		return nullptr;
	}
	std::wcout << L" Loaded texture at : " << fullpath.c_str() << std::endl;
	std::unique_ptr<Texture> textureResource = CreateTextureResource(image, filename);
	Texture* texPtr = textureResource.get();
	m_pScene->AddTexture(filename, std::move(textureResource));

	return texPtr;
}

Texture* ResourceManager::LoadGlbTexture(const wchar_t* texturename, const aiTexture* aiTex)
{

	std::wstring filename = texturename;
	Texture* existingTex = m_pScene->GetTexture(filename);
	if (existingTex != nullptr)
	{
		std::wcout << texturename << " already loaded." << std::endl;
		return existingTex;
	}
	DirectX::ScratchImage image = {};
	DirectX::TexMetadata metadata = {};

	// decode compressed texture data
	if (aiTex->mHeight == 0 )
	{
		std::wcout << L"Compressed texture data detected: " << texturename << std::endl;
		HRESULT hr = DirectX::LoadFromWICMemory(
		reinterpret_cast<const uint8_t*>(aiTex->pcData),
		aiTex->mWidth,
		DirectX::WIC_FLAGS_NONE,
		&metadata,
		image);
		if (FAILED(hr))
		{
			std::wcout << L"Failed to Load GLB texture: " << texturename << std::endl;
			return nullptr;
		}
	} else {
		std::wcout << L"Uncompressed texture data detected: " << texturename << std::endl;
		image.Initialize2D(
			DXGI_FORMAT_B8G8R8A8_UNORM,
			aiTex->mWidth,
			aiTex->mHeight,
			1,
			1
		);
		const DirectX::Image* img = image.GetImage(0, 0, 0);
		memcpy(img->pixels, aiTex->pcData, aiTex->mWidth * aiTex->mHeight * sizeof(aiTex->pcData[0]));
		if (!img || !img->pixels)
		{
			std::wcout << L"Failed to initialize uncompressed texture data: " << texturename << std::endl;
			return nullptr;
		}
	}
		std::wcout << L" Loaded glb texture: " << texturename << std::endl;
		std::unique_ptr<Texture> textureResource = CreateTextureResource(image, filename);
		Texture* texPtr = textureResource.get();
		m_pScene->AddTexture(filename, std::move(textureResource));

		return texPtr;
}

std::unique_ptr<Texture> ResourceManager::CreateTextureResource(DirectX::ScratchImage& image, std::wstring name)
{
	auto img = image.GetImage(0, 0, 0);
	auto metadata = image.GetMetadata();
	auto texture = std::make_unique<Texture>();
	D3D12_RESOURCE_DESC texDesc = {};
	D3D12_HEAP_PROPERTIES texProps = {};
	texDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	texDesc.Alignment = 0;
	texDesc.Width = img->width;
	texDesc.Height = img->height;
	texDesc.DepthOrArraySize = 1;
	texDesc.MipLevels = 1;
	texDesc.Format = metadata.format;
	texDesc.SampleDesc.Count = 1;
	texDesc.SampleDesc.Quality = 0;
	texDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	texDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
	texProps.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	texProps.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	texProps.Type = D3D12_HEAP_TYPE_DEFAULT;
	texProps.CreationNodeMask = 0;
	texProps.VisibleNodeMask = 0;
	auto hr = m_pDevice->CreateCommittedResource(
		&texProps,
		D3D12_HEAP_FLAG_NONE,
		&texDesc,
		D3D12_RESOURCE_STATE_COPY_DEST,
		nullptr,
		IID_PPV_ARGS(texture->resource.GetAddressOf())
	);
	if (FAILED(hr))
	{
		std::cout << "Failed to create texture resource." << std::endl;
		return nullptr;
	}
	ComPtr<ID3D12Resource> uploadHeap;
	UINT64 uploadBufferSize = GetRequiredIntermediateSize(texture->resource.Get(), 0, 1);
	D3D12_RESOURCE_DESC uploadDesc = CD3DX12_RESOURCE_DESC::Buffer(uploadBufferSize);
	CD3DX12_HEAP_PROPERTIES uploadProps(D3D12_HEAP_TYPE_UPLOAD);
	hr = m_pDevice->CreateCommittedResource(
		&uploadProps,
		D3D12_HEAP_FLAG_NONE,
		&uploadDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&uploadHeap)
	);
	if (FAILED(hr))
	{
		std::cout << "Failed to create upload heap for texture." << std::endl;
		return nullptr;
	}
	D3D12_SUBRESOURCE_DATA subresourcedata = {};
	subresourcedata.pData = img->pixels;
	subresourcedata.RowPitch = img->rowPitch;
	subresourcedata.SlicePitch = img->slicePitch;

	UINT64 result = UpdateSubresources(
		m_pCommandList.Get(),
		texture->resource.Get(),
		uploadHeap.Get(),
		0, 0, 1,
		&subresourcedata
	);
	if (result == 0)
	{
		std::cout << "Failed to update subresources for texture." << std::endl;
		return nullptr;
	}
	CD3DX12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(
		texture->resource.Get(),
		D3D12_RESOURCE_STATE_COPY_DEST,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
	);
	m_pCommandList->ResourceBarrier(1, &barrier);

	PendingTextureUpload pending;
	pending.uploadBuffer = uploadHeap;
	pending.name = name;
	m_pendingTextureUploads.push_back(pending);
	return texture;
}

void ResourceManager::CreateTextureSRV(Texture* texture, uint32_t descriptorIndex)
{
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Format = texture->resource->GetDesc().Format;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Texture2D.MostDetailedMip = 0;
	srvDesc.Texture2D.MipLevels = texture->resource->GetDesc().MipLevels;
	srvDesc.Texture2D.PlaneSlice = 0;
	srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
	UINT incrementSize = m_pDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	auto srvHandleCPU = m_pSrvHeap->GetCPUDescriptorHandleForHeapStart();
	srvHandleCPU.ptr += incrementSize * (descriptorIndex + maxCBVCount * m_config.frameCount);
	m_pDevice->CreateShaderResourceView(
		texture->resource.Get(),
		&srvDesc,
		srvHandleCPU
	);
}

bool ResourceManager::CreateMaterialDescriptorTable(DXMaterial* material)
{
	Texture* diffuseMap = m_pScene->GetTexture(material->DiffuseMapName);
	Texture* normalMap = m_pScene->GetTexture(material->NormalMapName);
	Texture* mrMap = m_pScene->GetTexture(material->MRMapName);
	if (diffuseMap == nullptr || normalMap == nullptr || mrMap == nullptr)
	{
		std::cout << "Failed to create material descriptor table: One or more textures are missing." << std::endl;
		return false;
	}
	uint32_t startdescriptorIndex = SRVDescriptorIndex;
	CreateTextureSRV(diffuseMap, startdescriptorIndex);
	CreateTextureSRV(normalMap, startdescriptorIndex + 1);
	CreateTextureSRV(mrMap, startdescriptorIndex + 2);
	SRVDescriptorIndex += 3;
	UINT incrementSize = m_pDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	auto srvHandleGPU = m_pSrvHeap->GetGPUDescriptorHandleForHeapStart();
	srvHandleGPU.ptr += incrementSize * ( startdescriptorIndex + maxCBVCount * m_config.frameCount);
	material->MaterialTexHandle = srvHandleGPU;
	return true;
}

void ResourceManager::UploadLoadedTextures()
{
	HRESULT hr = m_pCommandList->Close();
	if (FAILED(hr))
	{
		std::cout << "Failed to close command list for texture uploads." << std::endl;
		return;
	}
	ID3D12CommandList* cmdLists[] = { m_pCommandList.Get() };
	m_pCommandQueue->ExecuteCommandLists(1, cmdLists);
	WaitGPU();

	m_pendingTextureUploads.clear();
	m_pCommandList->Reset(m_pCommandAllocator.Get(), nullptr);
}

bool ResourceManager::CreateFallbackTextures()
{

	struct FallbackTexture
	{
		uint8_t data[4];
		std::wstring name;
	};
	FallbackTexture textures[] =
	{
		{ { 128, 128, 255, 255 }, L"Fallback_Normal" },
		{ { 0, 192, 0, 255 }, L"Fallback_MR" },
		{ { 255, 0, 255, 255 }, L"Fallback_Diffuse" },
	};
	for (auto& texture : textures)
	{
		DirectX::ScratchImage image = {};
		HRESULT hr = image.Initialize2D(
			DXGI_FORMAT_R8G8B8A8_UNORM,
			1, 1, 1, 1
		);
		if (FAILED(hr))
		{
			std::wcout << "Failed to initialize fallback texture:" << texture.name.c_str() << std::endl;
		}
		memcpy(image.GetPixels(),
			texture.data,
			sizeof(texture.data)
		);
		auto textureResource = CreateTextureResource(image, texture.name);
		if (textureResource == nullptr)
		{
			std::wcout << "Failed to create fallback texture: " << texture.name.c_str() << std::endl;
			return false;
		}
		m_pScene->AddTexture(texture.name, std::move(textureResource));
	}
	UploadLoadedTextures();
	return true;
};

LoadedModel* ResourceManager::GetLoadedModel(const std::wstring& filepath)
{
	auto it = m_loadedModels.find(filepath);
	if (it != m_loadedModels.end())
	{
		return it->second.get();
	}
	return nullptr;
}

void ResourceManager::ClearResources()
{
	/* do nothing*/
	return;
}

std::string ResourceManager::ToUTF8(const std::wstring& value)
{
	if (value.empty()) return std::string();
	int length = WideCharToMultiByte(
		CP_UTF8,
		0,
		value.data(),
		static_cast<int>(value.size()),
		nullptr,
		0,
		nullptr,
		nullptr
	);
	if (length == 0) return std::string();

	std::string utf8str(length, 0);
	WideCharToMultiByte(
		CP_UTF8,
		0,
		value.data(),
		static_cast<int>(value.size()),
		&utf8str[0],
		length,
		nullptr,
		nullptr
	);

	return utf8str;
}

void ResourceManager::WaitGPU()
{
	ComPtr<ID3D12Fence> fence;
	m_pDevice->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
	HANDLE fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
	m_pCommandQueue->Signal(fence.Get(), 1);
	fence->SetEventOnCompletion(1, fenceEvent);
	WaitForSingleObject(fenceEvent, INFINITE);
	CloseHandle(fenceEvent);
}
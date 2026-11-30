#include "Renderer/DXRenderer.h"
#include <iostream>
#include <cassert>
#include <memory>


template<typename T>
void SafeRelease(T*& ptr)
{
	if (ptr != nullptr)
	{
		ptr->Release();
		ptr = nullptr;
	}
}

namespace
{
	bool LoadShaderPair(const std::wstring shadername, ComPtr<ID3DBlob>& pVSBlob, ComPtr<ID3DBlob>& pPSBlob);
}


DXRenderer::DXRenderer(uint32_t width, uint32_t height, Scene* scene)
	:m_pDevice(nullptr),
	m_pQueue(nullptr),
	m_pSwapChain(nullptr),
	m_pColorBuffer{},
	m_pCmdAllocator{},
	m_pCmdList(nullptr),
	m_pHeapRTV(nullptr),
	m_pFence(nullptr),
	m_pHeapCBV_SRV_UAV(nullptr),
	m_pVB(nullptr),
	m_pCB{},
	m_pRootSignature(nullptr),
	m_Width(width),
	m_Height(height),
	m_Texture{},
	m_Scene(scene)
{
	/* Do Nothing */
}

DXRenderer::~DXRenderer()
{
	/* Do Nothing */
}

bool DXRenderer::InitD3D(HWND hwnd)
{
	auto hr = D3D12CreateDevice(
		nullptr,
		D3D_FEATURE_LEVEL_11_0,
		IID_PPV_ARGS(m_pDevice.GetAddressOf()));
	if (FAILED(hr))
	{
		return false;
	}

	{//Command Queue
		D3D12_COMMAND_QUEUE_DESC queueDesc = {};
		queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
		queueDesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
		queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
		queueDesc.NodeMask = 0;
		hr = m_pDevice->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(m_pQueue.GetAddressOf()));
		if (FAILED(hr))
		{
			return false;
		}
	}

	{//SwapChain
		IDXGIFactory4* pFactory = nullptr;
		hr = CreateDXGIFactory(IID_PPV_ARGS(&pFactory));
		if (FAILED(hr))
		{
			return false;
		}

		DXGI_SWAP_CHAIN_DESC swapDesc = {};
		swapDesc.BufferDesc.Width = m_Width;
		swapDesc.BufferDesc.Height = m_Height;
		swapDesc.BufferDesc.RefreshRate.Numerator = 60;
		swapDesc.BufferDesc.RefreshRate.Denominator = 1;
		swapDesc.BufferDesc.ScanlineOrdering = DXGI_MODE_SCANLINE_ORDER_UNSPECIFIED;
		swapDesc.BufferDesc.Scaling = DXGI_MODE_SCALING_UNSPECIFIED;
		swapDesc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		swapDesc.SampleDesc.Count = 1;
		swapDesc.SampleDesc.Quality = 0;
		swapDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		swapDesc.BufferCount = FrameCount;
		swapDesc.OutputWindow = hwnd;
		swapDesc.Windowed = TRUE;
		swapDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
		swapDesc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;

		IDXGISwapChain* pSwapChain = nullptr;
		hr = pFactory->CreateSwapChain(m_pQueue.Get(), &swapDesc, &pSwapChain);
		if (FAILED(hr))
		{
			SafeRelease(pFactory);
			return false;
		}


		hr = pSwapChain->QueryInterface(IID_PPV_ARGS(m_pSwapChain.GetAddressOf()));
		if (FAILED(hr))
		{
			SafeRelease(pFactory);
			SafeRelease(pSwapChain);
			std::cout << "Failed to query IDXGISwapChain3 interface." <<  std::endl;
			return false;
		}

		m_FrameIndex = m_pSwapChain->GetCurrentBackBufferIndex();
		SafeRelease(pFactory);
		SafeRelease(pSwapChain);
	}
	{
		for (auto i = 0u; i < FrameCount; ++i)
		{
			hr = m_pDevice->CreateCommandAllocator(
				D3D12_COMMAND_LIST_TYPE_DIRECT,
				IID_PPV_ARGS(m_pCmdAllocator[i].GetAddressOf()));
			if (FAILED(hr))
			{
				return false;
			}
		}
	}
	{
		hr = m_pDevice->CreateCommandList(
			0,
			D3D12_COMMAND_LIST_TYPE_DIRECT,
			m_pCmdAllocator[m_FrameIndex].Get(),
			nullptr,
			IID_PPV_ARGS(&m_pCmdList));
		if (FAILED(hr))
		{
			return false;
		}
	}

	{
		//Create RTV
		D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
		heapDesc.NumDescriptors = FrameCount;
		heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
		heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
		heapDesc.NodeMask = 0;

		hr = m_pDevice->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(m_pHeapRTV.GetAddressOf()));
		if (FAILED(hr))
		{
			std::cout << "Failed to create RTV descriptor heap." << std::abort;
			return false;
		}

		auto handle = m_pHeapRTV->GetCPUDescriptorHandleForHeapStart();
		auto incrementSize = m_pDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

		for (auto i = 0u; i < FrameCount; ++i)
		{
			hr = m_pSwapChain->GetBuffer(i, IID_PPV_ARGS(m_pColorBuffer[i].GetAddressOf()));
			if (FAILED(hr))
			{
				return false;
			}
			D3D12_RENDER_TARGET_VIEW_DESC viewDesc = {};
			viewDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
			viewDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
			viewDesc.Texture2D.MipSlice = 0;
			viewDesc.Texture2D.PlaneSlice = 0;

			m_pDevice->CreateRenderTargetView(
				m_pColorBuffer[i].Get(), &viewDesc, handle
			);

			m_HandleRTV[i] = handle;
			handle.ptr += incrementSize;
		}
	}

	{//Create Stencil and Depth Buffer
		D3D12_HEAP_PROPERTIES stencilProps = {};
		stencilProps.Type = D3D12_HEAP_TYPE_DEFAULT;
		stencilProps.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
		stencilProps.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
		stencilProps.CreationNodeMask = 1;
		stencilProps.VisibleNodeMask = 1;

		D3D12_RESOURCE_DESC stencilDesc = {};
		stencilDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		stencilDesc.Alignment = 0;
		stencilDesc.Width = m_Width;
		stencilDesc.Height = m_Height;
		stencilDesc.DepthOrArraySize = 1;
		stencilDesc.MipLevels = 1;
		stencilDesc.Format = DXGI_FORMAT_D32_FLOAT;
		stencilDesc.SampleDesc.Count = 1;
		stencilDesc.SampleDesc.Quality = 0;
		stencilDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
		stencilDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

		D3D12_CLEAR_VALUE clearValue = {};
		clearValue.Format = DXGI_FORMAT_D32_FLOAT;
		clearValue.DepthStencil.Depth = 1.0f;
		clearValue.DepthStencil.Stencil = 0;

		hr = m_pDevice->CreateCommittedResource(
			&stencilProps,
			D3D12_HEAP_FLAG_NONE,
			&stencilDesc,
			D3D12_RESOURCE_STATE_DEPTH_WRITE,
			&clearValue,
			IID_PPV_ARGS(m_pDepthBuffer.GetAddressOf()));;
		if (FAILED(hr))
		{
			std::cout << "Failed to create depth stencil buffer." << std::endl;
			return false;
		}

		D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
		heapDesc.NumDescriptors = 1;
		heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
		heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
		heapDesc.NodeMask = 0;

		hr = m_pDevice->CreateDescriptorHeap(
			&heapDesc,
			IID_PPV_ARGS(m_pHeapDSV.GetAddressOf()));
		if (FAILED(hr))
		{
			std::cout << "Failed to create DSV descriptor heap." << std::endl;
			return false;
		}

		auto handle = m_pHeapDSV->GetCPUDescriptorHandleForHeapStart();
		auto incrementSize = m_pDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);

		D3D12_DEPTH_STENCIL_VIEW_DESC viewDesc = {};
		viewDesc.Format = DXGI_FORMAT_D32_FLOAT;
		viewDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
		viewDesc.Texture2D.MipSlice = 0;
		viewDesc.Flags = D3D12_DSV_FLAG_NONE;

		m_pDevice->CreateDepthStencilView(
			m_pDepthBuffer.Get(),
			&viewDesc,
			handle);
		m_HandleDSV = handle;
	}

	{
		for (auto i = 0u; i < FrameCount; ++i)
		{
			m_FenceCounter[i] = 0;
		}

		hr = m_pDevice->CreateFence(
			m_FenceCounter[m_FrameIndex],
			D3D12_FENCE_FLAG_NONE,
			IID_PPV_ARGS(m_pFence.GetAddressOf()));
		if (FAILED(hr))
		{
			return false;
		}
		m_FenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
		if (m_FenceEvent == nullptr)
		{
			return false;
		}
	}

	m_pCmdList->Close();

	D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
	heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	heapDesc.NumDescriptors = maxCBVCount * FrameCount + maxTextureCount;
	heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	heapDesc.NodeMask = 0;

	hr = m_pDevice->CreateDescriptorHeap(
		&heapDesc, IID_PPV_ARGS(m_pHeapCBV_SRV_UAV.GetAddressOf()));
	if (FAILED(hr))
	{
		std::cout << "Failed to create CBV descriptor heap." << std::endl;
		return false;
	}

	return true;

}

bool DXRenderer::OnInit()
{
	
		//Create Depth Stencil State
	    m_DSState = {};
		m_DSState.DepthEnable = TRUE;
		m_DSState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
		m_DSState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
		m_DSState.StencilEnable = FALSE;

		//Descriptor Heap
		{

			//Create CBV
			const UINT objectCount = static_cast<UINT>(m_Scene->GetObjectCount());
			UINT incrementSize = m_pDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
			auto handleCPU = m_pHeapCBV_SRV_UAV->GetCPUDescriptorHandleForHeapStart();
			auto handleGPU = m_pHeapCBV_SRV_UAV->GetGPUDescriptorHandleForHeapStart();
			{
				Camera* mainCamera = m_Scene->cameras[m_Scene->mainCameraIndex];
				bool result = CreateCameraConstantBuffer(mainCamera);
				if (!result)
				{
					std::cout << "Failed to create constant buffer for camera." << std::endl;
					return false;
				}
			}
			for (Object* obj : m_Scene->objects)
			{
				if (obj->vertexBuffers.empty() || obj->indexBuffers.empty())
				{
					std::cout << "Skip Object without mesh." << std::endl;
					continue;
				}
					bool result = 0;
					result = CreateObjectConstantBuffer(obj);
					if (!result)
					{
						std::cout << "Failed to create constant buffer for object." << std::endl;
						return false;
					}
				if (m_cbvSlotIndex >= maxCBVCount)
				{
					std::cout << "Exceeded maximum CBV count." << std::endl;
					return false;
				}
			}
		}
	

	{
		auto flag = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
		flag |= D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS;
		flag |= D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS;
		flag |= D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;

		D3D12_ROOT_PARAMETER rootParam[4] = {};
		rootParam[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;  //Camera CBV
		rootParam[0].Descriptor.ShaderRegister = 0;		//b0
		rootParam[0].Descriptor.RegisterSpace = 0;
		rootParam[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

		rootParam[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;  //Object CBV
		rootParam[1].Descriptor.ShaderRegister = 1;		//b1
		rootParam[1].Descriptor.RegisterSpace = 0;
		rootParam[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

		rootParam[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; //Light CBV
		rootParam[2].Descriptor.ShaderRegister = 2;		//b2
		rootParam[2].Descriptor.RegisterSpace = 0;
		rootParam[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

		D3D12_DESCRIPTOR_RANGE range = {};
		range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		range.NumDescriptors = 3;
		range.BaseShaderRegister = 0;		//s0
		range.RegisterSpace = 0;
		range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		rootParam[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParam[3].DescriptorTable.NumDescriptorRanges = 1;
		rootParam[3].DescriptorTable.pDescriptorRanges = &range;
		rootParam[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

		D3D12_STATIC_SAMPLER_DESC samplerDesc = {};
		samplerDesc.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		samplerDesc.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		samplerDesc.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		samplerDesc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		samplerDesc.MipLODBias = D3D12_DEFAULT_MIP_LOD_BIAS;
		samplerDesc.MaxAnisotropy = 1;
		samplerDesc.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
		samplerDesc.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
		samplerDesc.MinLOD = -D3D12_FLOAT32_MAX;
		samplerDesc.MaxLOD = +D3D12_FLOAT32_MAX;
		samplerDesc.ShaderRegister = 0;
		samplerDesc.RegisterSpace = 0;
		samplerDesc.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;



		D3D12_ROOT_SIGNATURE_DESC rootDesc = {};
		rootDesc.NumParameters = _countof(rootParam);
		rootDesc.NumStaticSamplers = 1;
		rootDesc.pParameters = rootParam;
		rootDesc.pStaticSamplers = &samplerDesc;
		rootDesc.Flags = flag;

		ComPtr<ID3DBlob> pBlob;
		ComPtr<ID3DBlob> pErrorBlob;

		auto hr = D3D12SerializeRootSignature(
			&rootDesc,
			D3D_ROOT_SIGNATURE_VERSION_1_0,
			pBlob.GetAddressOf(),
			pErrorBlob.GetAddressOf());
		if (FAILED(hr))
		{
			if (pErrorBlob != nullptr)
			{
				std::cout << static_cast<const char*>(pErrorBlob->GetBufferPointer()) << std::endl;
			}
			
			std::cout << "Failed to selialize root signature." << std::endl;
			return false;
		}

		hr = m_pDevice->CreateRootSignature(
			0,
			pBlob->GetBufferPointer(),
			pBlob->GetBufferSize(),
			IID_PPV_ARGS(m_pRootSignature.GetAddressOf()));
		if (FAILED(hr))
		{
			std::cout << "Failed to create Root Signature" << std::endl;
			return false;
		}
	}

	bool flag = CreateBasicPSO();
	std::cout << "CreateBasicPSO() result: " << flag << std::endl;
	flag = CreateBasicLightingPSO();
	std::cout << "CreateBasicLightingPSO() result: " << flag << std::endl;

	{
		//Viewport and ScissorRect
		m_Viewport.TopLeftX = 0;
		m_Viewport.TopLeftY = 0;
		m_Viewport.Width = static_cast<float>(m_Width);
		m_Viewport.Height = static_cast<float>(m_Height);
		m_Viewport.MinDepth = 0.0f;
		m_Viewport.MaxDepth = 1.0f;

		m_Scissor.left = 0;
		m_Scissor.right = m_Width;
		m_Scissor.top = 0;
		m_Scissor.bottom = m_Height;
	}

	std::cout << "Finish OnInit()" << std::endl;

	return true;
}

bool DXRenderer::CreateBasicPSO()
{

	D3D12_INPUT_ELEMENT_DESC elements[3] = {};
	elements[0].SemanticName = "POSITION";
	elements[0].SemanticIndex = 0;
	elements[0].Format = DXGI_FORMAT_R32G32B32_FLOAT;
	elements[0].InputSlot = 0;
	elements[0].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	elements[0].InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
	elements[0].InstanceDataStepRate = 0;

	elements[1].SemanticName = "TEXCOORD";
	elements[1].SemanticIndex = 0;
	elements[1].Format = DXGI_FORMAT_R32G32_FLOAT;
	elements[1].InputSlot = 0;
	elements[1].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	elements[1].InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
	elements[1].InstanceDataStepRate = 0;

	elements[2].SemanticName = "NORMAL";
	elements[2].SemanticIndex = 0;
	elements[2].Format = DXGI_FORMAT_R32G32B32_FLOAT;
	elements[2].InputSlot = 0;
	elements[2].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	elements[2].InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
	elements[2].InstanceDataStepRate = 0;

	D3D12_RASTERIZER_DESC rastDesc = {};
	rastDesc.FillMode = D3D12_FILL_MODE_SOLID;
	rastDesc.CullMode = D3D12_CULL_MODE_NONE;
	rastDesc.FrontCounterClockwise = FALSE;
	rastDesc.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
	rastDesc.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
	rastDesc.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
	rastDesc.DepthClipEnable = FALSE;
	rastDesc.MultisampleEnable = FALSE;
	rastDesc.AntialiasedLineEnable = FALSE;
	rastDesc.ForcedSampleCount = 0;
	rastDesc.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;

	D3D12_RENDER_TARGET_BLEND_DESC blendDesc = {
		FALSE, FALSE,
		D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
	D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
	D3D12_LOGIC_OP_NOOP,
	D3D12_COLOR_WRITE_ENABLE_ALL };

	D3D12_BLEND_DESC descBS;
	descBS.AlphaToCoverageEnable = FALSE;
	descBS.IndependentBlendEnable = FALSE;
	for (UINT i = 0; i < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
	{
		descBS.RenderTarget[i] = blendDesc;
	}

	ComPtr<ID3DBlob> pVSBlob;
	ComPtr<ID3DBlob> pPSBlob;
	std::wstring shadername = L"SimpleTex";
	if (!LoadShaderPair(shadername, pVSBlob, pPSBlob))
	{
		std::wcout << "Failed to load shader pair:" << shadername.c_str() << std::endl;
		return false;
	}
	std::cout << "Successfully load shader function" << std::endl;

	D3D12_GRAPHICS_PIPELINE_STATE_DESC descPSO = {};
	descPSO.InputLayout = { elements, _countof(elements) };
	descPSO.pRootSignature = m_pRootSignature.Get();
	descPSO.VS = { pVSBlob->GetBufferPointer(), pVSBlob->GetBufferSize() };
	descPSO.PS = { pPSBlob->GetBufferPointer(), pPSBlob->GetBufferSize() };
	descPSO.RasterizerState = rastDesc;
	descPSO.BlendState = descBS;
	descPSO.DepthStencilState = m_DSState;
	descPSO.DepthStencilState.DepthEnable = TRUE;
	descPSO.DepthStencilState.StencilEnable = FALSE;
	descPSO.SampleMask = UINT_MAX;
	descPSO.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	descPSO.NumRenderTargets = 1;
	descPSO.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	descPSO.DSVFormat = DXGI_FORMAT_D32_FLOAT;
	descPSO.SampleDesc.Count = 1;
	descPSO.SampleDesc.Quality = 0;

	ComPtr<ID3D12PipelineState> pPSO;
	auto hr = m_pDevice->CreateGraphicsPipelineState(&descPSO, IID_PPV_ARGS(pPSO.GetAddressOf()));
	if (FAILED(hr))
	{
		std::cout << "Failed to create Pipeline State Object." << std::endl;
		return false;
	}
	m_PSOMap[PipelineKey::Basic] = pPSO;
	return true;
}

bool DXRenderer::CreateBasicLightingPSO()
{
	D3D12_INPUT_ELEMENT_DESC elements[3] = {};
	elements[0].SemanticName = "POSITION";
	elements[0].SemanticIndex = 0;
	elements[0].Format = DXGI_FORMAT_R32G32B32_FLOAT;
	elements[0].InputSlot = 0;
	elements[0].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	elements[0].InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
	elements[0].InstanceDataStepRate = 0;

	elements[1].SemanticName = "TEXCOORD";
	elements[1].SemanticIndex = 0;
	elements[1].Format = DXGI_FORMAT_R32G32_FLOAT;
	elements[1].InputSlot = 0;
	elements[1].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	elements[1].InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
	elements[1].InstanceDataStepRate = 0;

	elements[2].SemanticName = "NORMAL";
	elements[2].SemanticIndex = 0;
	elements[2].Format = DXGI_FORMAT_R32G32B32_FLOAT;
	elements[2].InputSlot = 0;
	elements[2].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	elements[2].InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
	elements[2].InstanceDataStepRate = 0;

	D3D12_RASTERIZER_DESC rastDesc = {};
	rastDesc.FillMode = D3D12_FILL_MODE_SOLID;
	rastDesc.CullMode = D3D12_CULL_MODE_FRONT;
	rastDesc.FrontCounterClockwise = FALSE;
	rastDesc.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
	rastDesc.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
	rastDesc.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
	rastDesc.DepthClipEnable = TRUE;
	rastDesc.MultisampleEnable = FALSE;
	rastDesc.AntialiasedLineEnable = FALSE;
	rastDesc.ForcedSampleCount = 0;
	rastDesc.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;

	D3D12_RENDER_TARGET_BLEND_DESC blendDesc = {
		FALSE, FALSE,
		D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
		D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
		D3D12_LOGIC_OP_NOOP,
		D3D12_COLOR_WRITE_ENABLE_ALL
	};

	D3D12_BLEND_DESC descBS;
	descBS.AlphaToCoverageEnable = FALSE;
	descBS.IndependentBlendEnable = FALSE;
	for (UINT i = 0; i < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
	{
		descBS.RenderTarget[i] = blendDesc;
	}

	ComPtr<ID3DBlob> pVSBlob;
	ComPtr<ID3DBlob> pPSBlob;

	std::wstring shadername = L"BasicLighting";
	if (!LoadShaderPair(shadername, pVSBlob, pPSBlob))
	{
		std::wcout << "Failed to load shader pair:" << shadername.c_str() << std::endl;
		return false;
	}
	std::cout << "Successfully load shader function" << std::endl;

	D3D12_GRAPHICS_PIPELINE_STATE_DESC descPSO = {};
	descPSO.InputLayout = { elements, _countof(elements) };
	descPSO.pRootSignature = m_pRootSignature.Get();
	descPSO.VS = { pVSBlob->GetBufferPointer(), pVSBlob->GetBufferSize() };
	descPSO.PS = { pPSBlob->GetBufferPointer(), pPSBlob->GetBufferSize() };
	descPSO.RasterizerState = rastDesc;
	descPSO.BlendState = descBS;
	descPSO.DepthStencilState = m_DSState;
	descPSO.DepthStencilState.DepthEnable = TRUE;
	descPSO.DepthStencilState.StencilEnable = FALSE;
	descPSO.SampleMask = UINT_MAX;
	descPSO.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	descPSO.NumRenderTargets = 1;
	descPSO.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	descPSO.DSVFormat = DXGI_FORMAT_D32_FLOAT;
	descPSO.SampleDesc.Count = 1;
	descPSO.SampleDesc.Quality = 0;

	ComPtr<ID3D12PipelineState> pPSO;
    auto hr = m_pDevice->CreateGraphicsPipelineState(&descPSO, IID_PPV_ARGS(pPSO.GetAddressOf()));
	if (FAILED(hr))
	{
		std::cout << "Failed to create BasicLighting Pipeline State Object. hr=0x"
		<< std::hex << hr << std::dec << std::endl;
		return false;
	}
	m_PSOMap[PipelineKey::BasicLighting] = pPSO;
	return true;
}

bool DXRenderer::CreateConstantBuffer(UINT CBSize, CBV_data(&cbvData)[FrameCount])
{
	uint32_t slotIdx = m_cbvSlotIndex;
	for (UINT frameIdx = 0; frameIdx < FrameCount; ++frameIdx)
	{
		UINT incrementSize = m_pDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
		CD3DX12_CPU_DESCRIPTOR_HANDLE handleCPU(
			m_pHeapCBV_SRV_UAV->GetCPUDescriptorHandleForHeapStart(),
			slotIdx * FrameCount + frameIdx,
			incrementSize);
		CD3DX12_GPU_DESCRIPTOR_HANDLE handleGPU(
			m_pHeapCBV_SRV_UAV->GetGPUDescriptorHandleForHeapStart(),
			slotIdx * FrameCount + frameIdx,
			incrementSize);

		ComPtr<ID3D12Resource> buffer;
		D3D12_HEAP_PROPERTIES heapProps = {};
		heapProps.Type = D3D12_HEAP_TYPE_UPLOAD;
		heapProps.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
		heapProps.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
		heapProps.CreationNodeMask = 1;
		heapProps.VisibleNodeMask = 1;
		
		D3D12_RESOURCE_DESC resDesc = {};
		resDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		resDesc.Alignment = 0;
		resDesc.Width = (CBSize + 255) & ~255;
		resDesc.Height = 1;
		resDesc.DepthOrArraySize = 1;
		resDesc.MipLevels = 1;
		resDesc.Format = DXGI_FORMAT_UNKNOWN;
		resDesc.SampleDesc.Count = 1;
		resDesc.SampleDesc.Quality = 0;
		resDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		resDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

		HRESULT hr = m_pDevice->CreateCommittedResource(
			&heapProps,
			D3D12_HEAP_FLAG_NONE,
			&resDesc,
			D3D12_RESOURCE_STATE_GENERIC_READ,
			nullptr,
			IID_PPV_ARGS(buffer.GetAddressOf()));
		if (FAILED(hr))
		{
			std::cout << "Failed to create constant buffer resource." << std::endl;
			return false;
		}
		D3D12_CONSTANT_BUFFER_VIEW_DESC cbvDesc = {};
		cbvDesc.BufferLocation = buffer->GetGPUVirtualAddress();
		cbvDesc.SizeInBytes = (CBSize + 255) & ~255;
		m_pDevice->CreateConstantBufferView(&cbvDesc, handleCPU);
		void* pBuffer = nullptr;
		hr = buffer->Map(0, nullptr, &pBuffer);
		if (FAILED(hr))
		{
			std::cout << "Failed to map constant buffer." << std::endl;
			return false;
		}
		cbvData[frameIdx].HandleCPU = handleCPU;
		cbvData[frameIdx].HandleGPU = handleGPU;
		cbvData[frameIdx].Buffer = buffer;
		cbvData[frameIdx].mappedBuffer = pBuffer;
	}
	m_cbvSlotIndex++;
	return true;
}

bool DXRenderer::CreateObjectConstantBuffer(Object* obj)
{
	CBV_data cbvData[FrameCount];
	if(!CreateConstantBuffer(sizeof(ObjectConstants), cbvData))
	{
		std::cout << "Failed to create constant buffer for object." << std::endl;
		return false;
	}

	for (UINT frameIdx = 0; frameIdx < FrameCount; ++frameIdx)
	{
		obj->cbv[frameIdx].HandleCPU = cbvData[frameIdx].HandleCPU;
		obj->cbv[frameIdx].HandleGPU = cbvData[frameIdx].HandleGPU;
		obj->cbv[frameIdx].pBuffer = reinterpret_cast<ObjectConstants*>(cbvData[frameIdx].mappedBuffer);
		obj->cbv[frameIdx].buffer = cbvData[frameIdx].Buffer;
	}
	return true;
}

bool DXRenderer::CreateCameraConstantBuffer(Camera* camera)
{
	CBV_data cbvData[FrameCount];
	if (!CreateConstantBuffer(sizeof(CameraConstants), cbvData))
	{
		std::cout << "Failed to create constant buffer for camera." << std::endl;
		return false;
	}

	for (UINT frameIdx = 0; frameIdx < FrameCount; ++frameIdx)
	{
		camera->cbv[frameIdx].HandleCPU = cbvData[frameIdx].HandleCPU;
		camera->cbv[frameIdx].HandleGPU = cbvData[frameIdx].HandleGPU;
		camera->cbv[frameIdx].pBuffer = reinterpret_cast<CameraConstants*>(cbvData[frameIdx].mappedBuffer);
		camera->cbv[frameIdx].buffer = cbvData[frameIdx].Buffer;
	}
	return true;
}

bool DXRenderer::CreateDirectionalLightConstantBuffer(DirectionalLight* light)
{
	CBV_data cbvData[FrameCount];
	if (!CreateConstantBuffer(sizeof(DirectionalLightConstants), cbvData))
	{
		std::cout << "Failed to create constant buffer for directional light." << std::endl;
		return false;
	}
	for (UINT frameIdx = 0; frameIdx < FrameCount; ++frameIdx)
	{
		light->cbv[frameIdx].HandleCPU = cbvData[frameIdx].HandleCPU;
		light->cbv[frameIdx].HandleGPU = cbvData[frameIdx].HandleGPU;
		light->cbv[frameIdx].pBuffer = reinterpret_cast<DirectionalLightConstants*>(cbvData[frameIdx].mappedBuffer);
		light->cbv[frameIdx].buffer = cbvData[frameIdx].Buffer;
	}
	return true;
}

void DXRenderer::UpdateObjectConstants()
{
	DirectX::XMMATRIX view = m_Scene->GetMainCameraViewMatrix();
	DirectX::XMMATRIX proj = m_Scene->GetMainCameraProjectionMatrix();
	for (auto* obj : m_Scene->objects)
	{
		if (obj->vertexBuffers.empty())
		{
			continue;
		}
		obj->cbv[m_FrameIndex].pBuffer->World = obj->worldMatrix;
	}
}

void DXRenderer::UpdateCameraConstants()
{
	DirectX::XMMATRIX view = m_Scene->GetMainCameraViewMatrix();
	DirectX::XMMATRIX proj = m_Scene->GetMainCameraProjectionMatrix();
	DirectX::XMFLOAT3 position = m_Scene->GetMainCameraPosition();
	Camera* camera = m_Scene->cameras[m_Scene->mainCameraIndex];
	camera->cbv[m_FrameIndex].pBuffer->View = view;
	camera->cbv[m_FrameIndex].pBuffer->Projection = proj;
	camera->cbv[m_FrameIndex].pBuffer->Position = position;
}

void DXRenderer::UpdateLightConstants()
{
	UpdateDirectionalLightConstants();
}

void DXRenderer::UpdateDirectionalLightConstants()
{
	for(auto& light : m_Scene->directionalLights)
	{
		DirectionalLight* dirLight = light.get();
		DirectionalLightConstants* lightConstants = dirLight->cbv[m_FrameIndex].pBuffer;
		lightConstants->direction = dirLight->direction;
		lightConstants->color = dirLight->color;
		lightConstants->intensity = dirLight->intensity;
	}
}

void DXRenderer::Render()
{
	m_pCmdAllocator[m_FrameIndex]->Reset();
	m_pCmdList->Reset(m_pCmdAllocator[m_FrameIndex].Get(), nullptr);

	D3D12_RESOURCE_BARRIER barrier = {};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
	barrier.Transition.pResource = m_pColorBuffer[m_FrameIndex].Get();
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;

	m_pCmdList->ResourceBarrier(1, &barrier);
	m_pCmdList->OMSetRenderTargets(1, &m_HandleRTV[m_FrameIndex], FALSE, &m_HandleDSV);

	float clearColor[] = { 0.25f, 0.25f, 0.25f, 1.0f };
	m_pCmdList->ClearRenderTargetView(m_HandleRTV[m_FrameIndex], clearColor, 0, nullptr);
	m_pCmdList->ClearDepthStencilView(m_HandleDSV, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);


	m_pCmdList->SetDescriptorHeaps(1, m_pHeapCBV_SRV_UAV.GetAddressOf());
	m_pCmdList->SetGraphicsRootSignature(m_pRootSignature.Get());
	m_pCmdList->SetGraphicsRootConstantBufferView(0, m_Scene->cameras[m_Scene->mainCameraIndex]->cbv[m_FrameIndex].buffer->GetGPUVirtualAddress()); //Camera CBV
	m_pCmdList->SetGraphicsRootConstantBufferView(2, m_Scene->directionalLights[0]->cbv[m_FrameIndex].buffer->GetGPUVirtualAddress()); //Light CBV
	m_pCmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_pCmdList->RSSetViewports(1, &m_Viewport);
	m_pCmdList->RSSetScissorRects(1, &m_Scissor);

	{
		for (auto* obj : m_Scene->objects)
		{
			if (obj->vertexBuffers.empty())
			{
				continue;
			}
			uint32_t matID = obj->materialIndex;
			DXMaterial* mat = m_Scene->GetMaterial(matID);
			if (mat)
			{
				PipelineKey key = mat->GetPipelineKey();
				if (m_PSOMap.find(key) == m_PSOMap.end())
				{
					std::cout << "Pipeline State Object not found for material: " << std::endl;
					continue;
				}
				m_pCmdList->SetPipelineState(m_PSOMap[key].Get());
				Texture* tex = m_Scene->GetTexture(mat->DiffuseMapName);
				if (tex)
				{
					m_pCmdList->SetGraphicsRootConstantBufferView(1, obj->cbv[m_FrameIndex].buffer->GetGPUVirtualAddress()); //Object CBV
					m_pCmdList->SetGraphicsRootDescriptorTable(3, mat->MaterialTexHandle);
					m_pCmdList->IASetVertexBuffers(0, 1, &obj->vertexBuffers[0].view);
					m_pCmdList->IASetIndexBuffer(&obj->indexBuffers[0].view);
					UINT indexCount = obj->indexBuffers[0].view.SizeInBytes / sizeof(uint32_t);
					m_pCmdList->DrawIndexedInstanced(indexCount, 1, 0, 0, 0);
				}
			}
		}

	}

	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
	barrier.Transition.pResource = m_pColorBuffer[m_FrameIndex].Get();
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;

	m_pCmdList->ResourceBarrier(1, &barrier);
	m_pCmdList->Close();

	ID3D12CommandList* ppCmdLists[] = { m_pCmdList.Get()};
	m_pQueue->ExecuteCommandLists(1, ppCmdLists);

	Present(1);
}

void DXRenderer::Present(uint32_t interval) {
	m_pSwapChain->Present(interval, 0);
	const auto currentValue = m_FenceCounter[m_FrameIndex];
	m_pQueue->Signal(m_pFence.Get(), currentValue);
	
	m_FrameIndex = m_pSwapChain->GetCurrentBackBufferIndex();

	if (m_pFence->GetCompletedValue() < m_FenceCounter[m_FrameIndex])
	{
		m_pFence->SetEventOnCompletion(m_FenceCounter[m_FrameIndex], m_FenceEvent);
		WaitForSingleObjectEx(m_FenceEvent, INFINITE, FALSE);
	}

	m_FenceCounter[m_FrameIndex] = currentValue + 1;
}

void DXRenderer::WaitGpu()
{
	assert(m_pQueue != nullptr);
	assert(m_pFence != nullptr);
	assert(m_FenceEvent != nullptr);

	m_pQueue->Signal(m_pFence.Get(), m_FenceCounter[m_FrameIndex]);
	m_pFence->SetEventOnCompletion(m_FenceCounter[m_FrameIndex], m_FenceEvent);

	WaitForSingleObjectEx(m_FenceEvent, INFINITE, FALSE);
	m_FenceCounter[m_FrameIndex]++;
}

void DXRenderer::TermD3D()
{
	WaitGpu();
	if (m_FenceEvent != nullptr)
	{
		CloseHandle(m_FenceEvent);
		m_FenceEvent = nullptr;
	}

	m_pFence.Reset();

	m_pHeapRTV.Reset();
	for (auto i = 0u; i < FrameCount; ++i)
	{
		m_pColorBuffer[i].Reset();
	}

	m_pCmdList.Reset();

	for (auto i = 0u; i < FrameCount; ++i)
	{
		m_pCmdAllocator[i].Reset();
	}

	m_pSwapChain.Reset();
	m_pQueue.Reset();

	m_pDevice.Reset();
}
namespace {
bool LoadShaderPair(const std::wstring shadername, ComPtr<ID3DBlob>& pVSBlob, ComPtr<ID3DBlob>& pPSBlob) {
		std::wstring shaderDir = L"Shaders";
		std::wstring shadernameVS = shaderDir + L"\\" + shadername + L"VS.cso";
		std::wstring shadernamePS = shaderDir + L"\\" + shadername + L"PS.cso";
		std::wstring fullpath;
		if (ResolveAssetPath(shadernameVS, fullpath))
		{
			auto hr = D3DReadFileToBlob(fullpath.c_str(), pVSBlob.GetAddressOf());
			if (FAILED(hr))
			{
				std::wcout << "Failed to load " << shadernameVS.c_str() << " vertex shader." << std::endl;
				return false;
			}
		}
		else
		{
			std::wcout << "Failed to find " << shadernameVS.c_str() << " vertex shader." << std::endl;
			return false;
		}

		if (ResolveAssetPath(shadernamePS, fullpath))
		{
			auto hr = D3DReadFileToBlob(fullpath.c_str(), pPSBlob.GetAddressOf());
			if (FAILED(hr))
			{
				std::wcout << "Failed to load " << shadernamePS.c_str() << " pixel shader." << std::endl;
				return false;
			}
		}
		else
		{
			std::wcout << "Failed to find " << shadernamePS.c_str() << " pixel shader." << std::endl;
			return false;
		}
		return true;
	}
}
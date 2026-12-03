#!/usr/bin/env node
'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const root = path.resolve(__dirname, '../..');
const native = path.join(root, 'experiments/2026-10-30-cote-ete-gt/native_v14/src');
const abi = fs.readFileSync(path.join(native, 'm3d_lumatrace_shader_abi.h'), 'utf8');
const dispatch = fs.readFileSync(path.join(native, 'm3d_lumatrace2_dispatch.h'), 'utf8');
const d3dHeader = fs.readFileSync(path.join(native, 'm3d_lumatrace_gpu_d3d11.h'), 'utf8');
const d3dInl = fs.readFileSync(path.join(native, 'm3d_lumatrace2_gpu_d3d11.inl'), 'utf8');
const limits = fs.readFileSync(path.join(native, 'm3d_lumatrace2_limits.h'), 'utf8');
const hlsl = fs.readFileSync(path.join(native, 'm3d_lumatrace_shader.h'), 'utf8');
const cmake = fs.readFileSync(path.join(root, 'v17/CMakeLists.txt'), 'utf8');
const hlslExtractor = fs.readFileSync(path.join(root, 'cmake/ExtractRawHlsl.cmake'), 'utf8');
const vkLt2Data = fs.readFileSync(path.join(root, 'v17/vulkan/m3d_vulkan_lt2_data.h'), 'utf8');
const vkRenderer = fs.readFileSync(path.join(root, 'v17/vulkan/m3d_vulkan.cpp'), 'utf8');
const vkMesh = fs.readFileSync(path.join(root, 'v17/vulkan/m3d_vulkan_mesh.h'), 'utf8');
const vkRaster = fs.readFileSync(path.join(root, 'v17/vulkan/shaders/raster.frag'), 'utf8');
const benchmark = fs.readFileSync(path.join(root, 'v17/backends/backend_stability_benchmark.cpp'), 'utf8');
const workflow = fs.readFileSync(path.join(root, '.github/workflows/benchmark-v17-modular-windows.yml'), 'utf8');

let assertions = 0;
function check(value, message) {
  assertions++;
  assert.ok(value, message);
}

for (const [label, source] of [['shader ABI', abi], ['dispatch view', dispatch]]) {
  check(!/\b(ID3D11|D3D11_|ComPtr|HRESULT|Vk[A-Z])\b/.test(source),
    label + ' must not depend on a graphics API');
}
for (const field of [
  'counts', 'lights', 'colors', 'probeDims', 'probeOrigin', 'probeSpan',
  'sunDirection', 'sunColor', 'preservedLayers', 'geometryLayout',
  'adaptiveZero', 'surfaceControls', 'cones'
]) check(abi.includes(field), 'missing ABI field ' + field);

const shaderFields = [
  'Counts', 'Lights', 'Colors', 'ProbeDims', 'ProbeOrigin', 'ProbeSpan',
  'SunDirection', 'SunColor', 'PreservedLayers', 'GeometryLayout',
  'AdaptiveZero', 'SurfaceControls', 'Cones'
];
const cbuffer = hlsl.match(/cbuffer\s+Params[^\{]*\{([\s\S]*?)\};/);
check(Boolean(cbuffer), 'existing HLSL Params cbuffer is present');
let cursor = -1;
for (const field of shaderFields) {
  const next = cbuffer[1].indexOf(field);
  check(next > cursor, 'HLSL cbuffer field order changed at ' + field);
  cursor = next;
}
for (const [field, offset] of [
  ['counts', 0], ['lights', 16], ['colors', 4112], ['probeDims', 8208],
  ['preservedLayers', 8288], ['geometryLayout', 9312],
  ['adaptiveZero', 9328], ['surfaceControls', 11376], ['cones', 11392]
]) check(abi.includes('offsetof(Params,' + field + ')==' + offset),
  'missing fixed ABI offset for ' + field);
check(abi.includes('sizeof(Params)==15488'), 'ABI byte size changed');
check(d3dHeader.includes('using Params = lumatrace_shader_abi::Params;'),
  'DX11 must consume the shared parameter ABI');
check(d3dHeader.includes('const lumatrace2::DispatchView& view'),
  'DX11 submission must consume the neutral dispatch view');
check(d3dInl.includes('makeDispatchView(extendedPlan_,view)'),
  'DX11 adapter must create the shared dispatch view');
check(d3dInl.includes('view.groupCountX') && d3dInl.includes('view.workData'),
  'DX11 dispatch must consume shared work pointer and group count');
check(d3dInl.includes('validLocalLights(extendedParams_)'),
  'DX11 light validation must use the neutral contract');
check(vkLt2Data.includes('struct HlslVertex') && vkLt2Data.includes('sizeof(HlslVertex)==16'),
  'Vulkan LT2 must use a compact 16-byte vertex stream');
check(vkLt2Data.includes('geometryLayout[0]=4u'),
  'Vulkan LT2 compact position/normal layout flag changed');
check(vkLt2Data.includes('normalPacked)==12') && hlsl.includes('loadVulkanLt2Vertex'),
  'Vulkan LT2 compact vertex offsets and shader loader must agree');
check(vkLt2Data.includes('cpu.objectToTriangle.size()!=scene.obj.size()') &&
      vkLt2Data.includes('bvh.primitiveCount') && vkLt2Data.includes('cpu.primitiveOrder.size()'),
  'Vulkan LT2 geometry packer must validate scene, compact map and BVH bounds');
check(vkLt2Data.includes('surface_continuity::forEachLumaLight') &&
      vkLt2Data.includes('lumatrace_shader_abi::validLocalLights(p)'),
  'Vulkan LT2 must reuse shared light enumeration and the common ABI validator');
check(limits.includes('parseWorkBudget(const char* raw)'),
  'work-budget parser must be backend neutral');
const rawStart = hlsl.indexOf('R"HLSL(');
const rawEnd = hlsl.indexOf(')HLSL"', rawStart + 7);
check(rawStart >= 0 && rawEnd > rawStart, 'canonical compute HLSL raw string delimiters are intact');
const canonicalHlsl = hlsl.slice(rawStart + 7, rawEnd);
check(canonicalHlsl.includes('[numthreads(64,1,1)] void CSShadeSelectedPoints'),
  'canonical HLSL contains the LT2 selected-points entry point');
check(canonicalHlsl.includes('[numthreads(64,1,1)] void CSShadeTriangles'),
  'canonical HLSL retains the existing DX11 per-triangle radiance entry point');
check(canonicalHlsl.includes('[numthreads(64,1,1)] void CSShadeTrianglesVulkan') &&
      canonicalHlsl.includes('Radiance[id]=float4(localLightsAt(id,p,n),1);') &&
      canonicalHlsl.includes('Vertex a=loadVulkanLt2Vertex(id*3u)'),
  'Vulkan LT2 center radiance is computed from its shared light/BVH kernel');
check(canonicalHlsl.includes('ni>=Counts.z') && canonicalHlsl.includes('j>=Counts.y-n.first') &&
      canonicalHlsl.includes('kids[k]<Counts.z'),
  'LT2 Vulkan BVH traversal guards node and primitive-order bounds');
check(canonicalHlsl.includes('Vertex loadVulkanLt2Vertex') &&
      canonicalHlsl.includes('(GeometryLayout.x&4u)!=0u?16u:') &&
      canonicalHlsl.includes('loadVulkanLt2Vertex(id*3u)') &&
      canonicalHlsl.includes('loadVulkanLt2Vertex(id*3u+corner)') &&
      vkRaster.includes('flags&4u)!=0u?4u:9u') &&
      vkRaster.includes('uintBitsToFloat(uvec3(lt2GeometryWords[address]'),
  'Vulkan LT2 kernels and raster must agree on the compact position/normal stride');
check(hlslExtractor.includes('R\\"HLSL(') && hlslExtractor.includes(')HLSL\\"'),
  'CMake extractor uses the exact canonical raw-string delimiters');
check(cmake.includes('lumatrace_lt2_${lt2_kernel_name}.comp.spv') &&
      cmake.includes('CSShadeTrianglesVulkan CSShadeSelectedPoints') &&
      cmake.includes('-S comp -e ${lt2_entry}') &&
      cmake.includes('--shift-ubo-binding comp 0 0') &&
      cmake.includes('--shift-ssbo-binding comp 16 0') &&
      cmake.includes('--shift-uav-binding comp 32 0') &&
      cmake.includes('list(APPEND V17_VULKAN_SPIRV ${lt2_spv_outputs})'),
  'Vulkan build compiles both LT2 kernels with disjoint explicit descriptor binding ranges');
check(vkRenderer.includes('CSShadeTrianglesVulkan') &&
      vkRenderer.includes('M3D_V17_LUMATRACE2_VULKAN') &&
      vkRenderer.includes('vkCmdDispatch(cmd_,(lt2CpuScene_.triangleCount+63u)/64u,1,1)'),
  'Vulkan LT2 selects and dispatches its native center-radiance kernel');
check(vkRenderer.includes('&lt2CpuScene_.objectToTriangle') &&
      vkRenderer.includes('static_cast<const void*>(lt2Plan_.states.data())') &&
      vkRenderer.includes('f.lt2IndexBounds[2]=lt2Geometry_.params.geometryLayout[0]') &&
      vkRenderer.includes('stats.vulkanLt2Enabled=lt2Requested_&&lt2BuffersReady_'),
  'LT2 compact identity, type-safe state uploads and active dispatch reporting are wired');
check(vkMesh.includes('uint32_t primitiveId=UINT32_MAX') && vkRaster.includes('lt2PrimitiveId'),
  'raster primitive identity is carried from the Vulkan mesh to the LT2 fragment stage');
check(benchmark.includes('"LT2_Vulkan",5,true,false,false,false,false,true') &&
      benchmark.includes('M3D_V17_LUMATRACE2_VULKAN') &&
      workflow.includes("@('DX11', 'LT2_DX11', 'LT2_Vulkan', 'Vulkan')"),
  '18-frame Windows benchmark contains a separately validated LT2 Vulkan profile');

const budget = 4096;
const defaultBudget = 512;
function parseBudget(raw) {
  if (raw === null || raw === undefined) return defaultBudget;
  const text = String(raw).trimStart();
  const match = /^[+-]?\d+/.exec(text);
  if (!match || text.slice(match[0].length).length !== 0) return defaultBudget;
  const value = Number(match[0]);
  return Number.isSafeInteger(value) && value >= 64 && value <= budget ? value : defaultBudget;
}
function makeViewModel(workCount, sampleStateCount, dirty, begin, end) {
  if (!Number.isSafeInteger(workCount) || workCount < 0 || workCount > budget) return null;
  if (!Number.isSafeInteger(sampleStateCount) || sampleStateCount < 0 || sampleStateCount > 0xffffffff) return null;
  if (dirty && (begin < 0 || begin >= end || end > sampleStateCount)) return null;
  return { workCount, groupCountX: Math.ceil(workCount / 64), dirty, begin, end };
}

let seed = 0x4c543201;
function next() {
  seed ^= seed << 13; seed >>>= 0;
  seed ^= seed >>> 17; seed >>>= 0;
  seed ^= seed << 5; seed >>>= 0;
  return seed >>> 0;
}
const edges = [0, 1, 63, 64, 65, 127, 128, budget - 1, budget, budget + 1];
for (let i = 0; i < 1000; i++) {
  const workCount = i % 4 === 0 ? edges[next() % edges.length] : next() % (budget + 2);
  const stateCount = next() % 8193;
  const dirty = (next() & 1) !== 0;
  const begin = next() % (stateCount + 2);
  const end = next() % (stateCount + 2);
  const view = makeViewModel(workCount, stateCount, dirty, begin, end);
  const shouldBeValid = workCount <= budget && (!dirty || (begin < end && end <= stateCount));
  check(Boolean(view) === shouldBeValid, 'dispatch validity model mismatch at case ' + i);
  if (view) {
    check(view.groupCountX === Math.ceil(workCount / 64), 'dispatch group count mismatch at case ' + i);
    check(view.groupCountX <= 64, 'dispatch group limit exceeded at case ' + i);
    check(!dirty || (view.begin < view.end && view.end <= stateCount),
      'dirty state interval escaped bounds at case ' + i);
  }

  const budgetInputs = [null, '', 'not-a-number', '63', '64', '512', '4096', '4097', '64x',
    String((next() % 5000) - 200), '  ' + String(next() % 4097)];
  const raw = budgetInputs[next() % budgetInputs.length];
  const parsed = parseBudget(raw);
  check(parsed >= 64 && parsed <= budget, 'parsed budget outside supported range at case ' + i);
  if (raw === '64' || raw === '512' || raw === '4096') check(parsed === Number(raw), 'valid budget changed');
}
console.log('LT2 backend-neutral preflight: PASS');
console.log('static contract checks: ' + assertions + ' assertions');
console.log('deterministic dispatch/budget simulation cases: 1000');
console.log('seed: 0x4c543201; no C++/HLSL compile or GPU rendering performed');

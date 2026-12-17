@echo off
cd /d "%~dp0"
set CSE_WARP_GENESIS_002=1
set CSE_WARP_ESCARGOT_ATLAS_010=1
set CSE_WARP_ZE2_VISIBILITY=1
set CSE_WARP_ZE2_HITS=0
set CSE_WARP_ZE2_SHARED_LIGHT=0
start "" "%~dp0moteur3d_v17.exe"

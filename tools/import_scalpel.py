"""Import the approved CC-BY Fab scalpel into the ALIVE Unreal project."""
from pathlib import Path
import unreal

project_dir = Path(unreal.Paths.project_dir())
source = project_dir / "Saved" / "ScapleDownload" / "source" / "fbx" / "scaple-v3" / "scaple-v3.fbx"
if not source.exists():
    raise RuntimeError(f"Scalpel source missing: {source}")

options = unreal.FbxImportUI()
options.import_as_skeletal = False
options.import_mesh = True
options.import_materials = False
options.import_textures = False
options.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
options.static_mesh_import_data.combine_meshes = True
options.static_mesh_import_data.generate_lightmap_u_vs = True

job = unreal.AssetImportTask()
job.filename = str(source)
job.destination_path = "/Game/ALIVE/Props/Scalpel"
job.destination_name = "SM_Scalpel"
job.automated = True
job.replace_existing = True
job.save = True
job.options = options

unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([job])
if not job.imported_object_paths:
    raise RuntimeError("Fab scalpel import produced no Unreal asset")
unreal.EditorAssetLibrary.save_directory(job.destination_path, only_if_is_dirty=False, recursive=True)
unreal.log(f"Imported Fab scalpel: {job.imported_object_paths}")
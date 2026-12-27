"""Vertex-coloured soft particles for MRDamageEffects. No external textures."""
import unreal as u

lib = u.MaterialEditingLibrary
assets = u.EditorAssetLibrary
path = '/Game/MR/Materials/M_MRDamageMist'
if assets.does_asset_exist(path):
    mat = assets.load_asset(path)
    lib.delete_all_material_expressions(mat)
else:
    mat = u.AssetToolsHelpers.get_asset_tools().create_asset(
        'M_MRDamageMist', '/Game/MR/Materials', u.Material, u.MaterialFactoryNew())
mat.set_editor_property('blend_mode', u.BlendMode.BLEND_TRANSLUCENT)
mat.set_editor_property('shading_model', u.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property('two_sided', True)
vertex = lib.create_material_expression(mat, u.MaterialExpressionVertexColor, -320, 0)
for channel, prop in [('', u.MaterialProperty.MP_EMISSIVE_COLOR), ('A', u.MaterialProperty.MP_OPACITY)]:
    if not lib.connect_material_property(vertex, channel, prop):
        raise RuntimeError('Damage particle channel failed: '+channel)
lib.recompile_material(mat)
if not assets.save_loaded_asset(mat, False):
    raise RuntimeError('Failed to save '+path)
u.log('MR: saved M_MRDamageMist')

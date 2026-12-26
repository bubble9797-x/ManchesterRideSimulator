"""Creates M_MRCity, the instanced material for traffic, pedestrians and trams (World/MRCityPool.cpp).

Parameters: Color, Roughness, Metallic, Emissive. It is separate from M_MRSurface because the
instanced mesh usage flag has to be saved in the asset: a packaged game cannot add it later.
"""
import unreal

M = unreal.MaterialEditingLibrary
E = unreal.EditorAssetLibrary
P = unreal.MaterialProperty
PATH = '/Game/MR/Materials/M_MRCity'

if E.does_asset_exist(PATH):
    material = E.load_asset(PATH)
    M.delete_all_material_expressions(material)
else:
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset('M_MRCity', '/Game/MR/Materials', unreal.Material, unreal.MaterialFactoryNew())
if not material:
    raise RuntimeError('Could not create M_MRCity')

def parameter(kind, name, value, y):
    node = M.create_material_expression(material, kind, -500, y)
    node.set_editor_property('parameter_name', name)
    node.set_editor_property('default_value', value)
    return node

def connect(ok, what):
    if not ok:
        raise RuntimeError('Could not connect ' + what)

colour = parameter(unreal.MaterialExpressionVectorParameter, 'Color', unreal.LinearColor(0.5, 0.5, 0.5, 1.0), 0)
rough = parameter(unreal.MaterialExpressionScalarParameter, 'Roughness', 0.6, 220)
metal = parameter(unreal.MaterialExpressionScalarParameter, 'Metallic', 0.0, 320)
glow = parameter(unreal.MaterialExpressionScalarParameter, 'Emissive', 0.0, 420)
light = M.create_material_expression(material, unreal.MaterialExpressionMultiply, -200, 400)
connect(M.connect_material_expressions(colour, '', light, 'A'), 'colour')
connect(M.connect_material_expressions(glow, '', light, 'B'), 'glow')
connect(M.connect_material_property(colour, '', P.MP_BASE_COLOR), 'base colour')
connect(M.connect_material_property(rough, '', P.MP_ROUGHNESS), 'roughness')
connect(M.connect_material_property(metal, '', P.MP_METALLIC), 'metallic')
connect(M.connect_material_property(light, '', P.MP_EMISSIVE_COLOR), 'emissive')
material.set_editor_property('used_with_instanced_static_meshes', True)
M.recompile_material(material)
if not E.save_loaded_asset(material, False):
    raise RuntimeError('Could not save M_MRCity')
if not material.get_editor_property('used_with_instanced_static_meshes') or not E.does_asset_exist(PATH):
    raise RuntimeError('M_MRCity was not saved for instanced meshes')
unreal.log('MR: saved M_MRCity')

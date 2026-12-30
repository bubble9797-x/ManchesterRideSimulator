"""Creates M_MRPicture: a lit two-sided material showing one picture (posters). Parameters: Picture, Glow."""
import unreal

M = unreal.MaterialEditingLibrary
E = unreal.EditorAssetLibrary
P = unreal.MaterialProperty
PATH = '/Game/MR/Materials/M_MRPicture'

if E.does_asset_exist(PATH):
    material = E.load_asset(PATH)
    M.delete_all_material_expressions(material)
else:
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset('M_MRPicture', '/Game/MR/Materials', unreal.Material, unreal.MaterialFactoryNew())
if not material:
    raise RuntimeError('Could not create M_MRPicture')

def connect(ok, what):
    if not ok:
        raise RuntimeError('Could not connect ' + what)

picture = M.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -600, 0)
picture.set_editor_property('parameter_name', 'Picture')
picture.set_editor_property('texture', E.load_asset('/Engine/EngineResources/DefaultTexture'))
glow = M.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -600, 320)
glow.set_editor_property('parameter_name', 'Glow')
glow.set_editor_property('default_value', 0.0)
rough = M.create_material_expression(material, unreal.MaterialExpressionConstant, -300, 220)
rough.set_editor_property('r', 0.75)
light = M.create_material_expression(material, unreal.MaterialExpressionMultiply, -300, 320)
connect(M.connect_material_expressions(picture, 'RGB', light, 'A'), 'picture light')
connect(M.connect_material_expressions(glow, '', light, 'B'), 'glow')
connect(M.connect_material_property(picture, 'RGB', P.MP_BASE_COLOR), 'colour')
connect(M.connect_material_property(rough, '', P.MP_ROUGHNESS), 'roughness')
connect(M.connect_material_property(light, '', P.MP_EMISSIVE_COLOR), 'light')
material.set_editor_property('two_sided', True)
M.recompile_material(material)
if not E.save_loaded_asset(material, False) or not E.does_asset_exist(PATH):
    raise RuntimeError('Could not save M_MRPicture')
unreal.log('MR: saved M_MRPicture')

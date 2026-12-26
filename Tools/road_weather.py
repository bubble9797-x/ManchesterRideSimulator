"""Add weather inputs to the generated ground material. Run after make_materials.py."""
import unreal

M = unreal.MaterialEditingLibrary
E = unreal.EditorAssetLibrary
material = E.load_asset('/Game/MR/Materials/M_MRGround')
types = unreal.CustomMaterialOutputType
properties = unreal.MaterialProperty

def scalar(name, y):
    node = M.create_material_expression(material, unreal.MaterialExpressionScalarParameter, 0, y)
    node.set_editor_property('parameter_name', name)
    node.set_editor_property('default_value', 0.0)
    return node

def expression(code, inputs, output, x, y):
    node = M.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    node.set_editor_property('code', code)
    node.set_editor_property('output_type', output)
    pins = []
    for name, _ in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property('input_name', name)
        pins.append(pin)
    node.set_editor_property('inputs', pins)
    for name, source in inputs:
        if not M.connect_material_expressions(source, '', node, name):
            raise RuntimeError('Cannot connect '+name)
    return node

# Cheap, world-anchored value noise. Puddles emerge only after enough water has accumulated.
water = """
if (Wet < 0.001) return float3(0,0,0);
float pool = 0;
if (Detail > 0.5 && Wet > 0.20)
{
    float2 p = WorldPos.xy / float2(195.0,145.0);
    float2 i = floor(p);
    float2 f = frac(p);
    f = f*f*(3.0-2.0*f);
    float4 cells = dot(i,float2(13.13,79.71)) + float4(0,13.13,79.71,92.84);
    float4 values = frac(sin(cells)*4375.83);
    float basin = lerp(lerp(values.x,values.y,f.x),lerp(values.z,values.w,f.x),f.y);
    float edge = 1.18 - 0.56 * Wet;
    pool = smoothstep(edge-0.035,edge+0.045,basin)*smoothstep(0.94,0.999,abs(UpVector.z));
}
return float3(Wet,pool,0);
"""

def augment():
    if not material:
        raise RuntimeError('Generate M_MRGround first')
    if 'RoadWetness' in [str(p) for p in M.get_scalar_parameter_names(material)]:
        unreal.log('MR: ground weather inputs already installed')
        return
    wet = scalar('RoadWetness', 0)
    detail = scalar('PoolDetail', 120)
    pos = M.create_material_expression(material, unreal.MaterialExpressionWorldPosition, 0, 260)
    normal = M.create_material_expression(material, unreal.MaterialExpressionVertexNormalWS, 0, 380)
    mask = expression(water,[('Wet',wet),('Detail',detail),('WorldPos',pos),('UpVector',normal)],types.CMOT_FLOAT3,400,0)
    for i,(prop,kind,code) in enumerate([
            (properties.MP_BASE_COLOR, types.CMOT_FLOAT3, 'return Dry * (1.0-0.24*Film.x-0.12*Film.y);'),
            (properties.MP_ROUGHNESS, types.CMOT_FLOAT1, 'return lerp(Dry,lerp(0.23,0.065,Film.y),Film.x);'),
            (properties.MP_NORMAL, types.CMOT_FLOAT3, 'return normalize(lerp(Dry,float3(0,0,1),0.87*Film.y));')]):
        dry = M.get_material_property_input_node(material,prop)
        if not dry:
            raise RuntimeError('Missing dry material input '+str(prop))
        node = expression(code,[('Dry',dry),('Film',mask)],kind,780,i*220)
        if not M.connect_material_property(node,'',prop):
            raise RuntimeError('Material output failed '+str(prop))
    M.recompile_material(material)
    if not E.save_loaded_asset(material,False):
        raise RuntimeError('Could not save weather material')
    unreal.log('MR: saved rain and puddle inputs')

augment()


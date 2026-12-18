"""Check checked-in contracts; not a compiler or general QC/SMD parser."""
from pathlib import Path
import json
import re

root = Path(__file__).resolve().parents[1]
source = (root.parent / 'source-engine/utils/studiomdl/studiomdl.cpp').read_text()
table = source.split('} g_Commands[] =', 1)[1].split('void ParseScript (void)', 1)[0]
reference = re.findall(r'^\s*\{\s*"(\$[^" ]+)"\s*,\s*(\w+)\s*\}', table, re.M)
capabilities = json.loads((root / 'spec/capabilities.json').read_text())
assert [(x['name'], x['reference_handler']) for x in capabilities['commands']] == reference
assert len(reference) == 94
controlled = {'$surfaceprop','$jointsurfaceprop','$jointcontents','$contents','$attachment','$bonemerge','$screenalign','$noforcedfade','$renamematerial',
              '$opaque','$mostlyopaque','$obsolete','$forcephonemecrossfade','$ambientboost','$donotcastshadows','$casttextureshadows','$constantdirectionallight','$allowrootlods','$checkuv'}
assert all(x['status'] == ('controlled-subset' if x['name'] in controlled else 'unimplemented') for x in capabilities['commands'])
assert capabilities['status'] == 'experimental-subsets'
assert capabilities['command_status_scope'] == 'complete-reference-semantics'
assert set(capabilities['experimental_qc_subsets']) == {'$poseparameter','$cmdlist','$calctransitions','$skiptransition','$motionrollback','$weightlist','$defaultweightlist','$modelname','$surfaceprop','$jointsurfaceprop','$jointcontents','$contents','$noforcedfade','$opaque','$mostlyopaque','$obsolete','$forcephonemecrossfade','$ambientboost','$donotcastshadows','$casttextureshadows','$constantdirectionallight','$allowrootlods','$checkuv','$cdmaterials','$body','$bodygroup','$texturegroup','$attachment','$bonemerge','$screenalign','$hbox','$hboxset','$animation','$sequence','$scale','$origin','$upaxis','$renamebone','$renamematerial','$eyeposition','$illumposition','$bbox','$cbox','$maxeyedeflection','$hierarchy','$heirarchy','$insertbone'}
assert set(capabilities['experimental_auxiliary_syntax']) == {'$toolchain_node','$toolchain_route','$include','$definevariable','$definemacro'}
assert len(set(capabilities['business_domains']['partial'])) == 7
assert capabilities['business_domains']['fully_accepted'] == []
assert len(set(capabilities['experimental_header_flags'])) == 8
assert set(capabilities['experimental_path_commands']) == {'$cd','$pushd','$popd'}
review=(root.parent/'docs/model-toolchain/STUDIOMDL-QC94-REVIEW-PLAN.md').read_text()
assert re.findall(r'^\| (\$\w+) \|',review,re.M)==[x[0] for x in reference]
for name in ('triangle', 'shared-quad', 'two-bone'):
    directory = root / 'tests/fixtures' / name
    expected = json.loads((directory / 'expected.json').read_text())
    text = (directory / 'reference.smd').read_text()
    nodes = text.split('nodes\n')[1].split('end\n')[0].splitlines()
    triangles = text.split('triangles\n')[1].split('end\n')[0].splitlines()
    assert len(nodes) == expected['source_bones']
    assert len(triangles) == expected['source_triangles'] * 4
    vertices = []
    for i, line in enumerate(triangles):
        if i % 4:
            fields = line.split()
            count = int(fields[9])
            assert len(fields) == 10 + 2 * count
            weights = [float(fields[j]) for j in range(11, len(fields), 2)]
            assert abs(sum(weights) - 1) < 1e-6
            vertices.append(tuple(fields))
        else:
            assert line in expected['materials']
    assert len(set(vertices)) == expected['unique_attribute_vertices']
    assert '"reference.smd"' in (directory / 'model.qc').read_text()
    assert expected['reference_compiler'] == expected['target_engine'] == 'not-run'
print('Capability inventory and self-authored fixture contracts passed')

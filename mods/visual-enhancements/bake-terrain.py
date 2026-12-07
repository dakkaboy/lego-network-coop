import json,re,struct,math
from pathlib import Path
import argparse
parser=argparse.ArgumentParser()
parser.add_argument("analysis",type=Path)
parser.add_argument("output",type=Path)
args=parser.parse_args()
data=json.loads((args.analysis/'dno-records.json').read_bytes())
links=json.loads((args.analysis/'dno-object-bindings.json').read_bytes())['files']
levels=(args.analysis/'game-data/LEVELS/LEVELS.TXT').read_text(encoding="cp1252")
args.output.mkdir(parents=True,exist_ok=True)
count=objects=0
for block in re.findall(r'(?im)^level_start\s*\n(.*?)^level_end',levels,re.S):
    fields=dict(re.findall(r'(?im)^\s*(dir|file|common_dir|common_file)\s+"([^"]+)"',block))
    if not {'file','dir'}<=fields.keys():continue
    out=bytearray()
    ranges=[]
    for prefix in ('','common_'):
        if prefix+'dir' not in fields or prefix+'file' not in fields:continue
        key=('LEVELS/'+fields[prefix+'dir'].replace(chr(92),'/')+'/'+fields[prefix+'file']+'.DNO').upper()
        for rec in links.get(key,{}).get('group11',[]):
            mesh=data[key]['group11'][rec['slot']]
            names={o.get('name') for o in rec['objects'] if o['transform_slot_on_disk']==65535}
            for name in sorted(n for n in names if n and re.fullmatch(r'[A-Za-z0-9_]{1,63}',n)):
                fixed=name.lower().startswith('terrain') and not prefix
                if name.lower().startswith('terrain') and not fixed:continue
                first=len(out)//12
                for face in mesh['five_word_records']:
                    for a,b,c in [(face[0],face[1],face[2]),(face[0],face[2],face[3])]:
                        if len({a,b,c})!=3:continue
                        xyz=[x for i in [a,b,c] for x in mesh['vectors'][i][:3]]
                        if all(x is not None and math.isfinite(x) for x in xyz):out.extend(struct.pack('<9f',*xyz))
                if not fixed and len(out)//12>first:
                    ranges.append(f"{name} {first} {len(out)//12-first}")
    if out:
        stem=fields['file'].upper()
        (args.output/(stem+'.tri')).write_bytes(out)
        (args.output/(stem+'.ranges')).write_text('\n'.join(ranges))
        count+=1
        objects+=len(ranges)
print(count,'level entries,',objects,'named mesh ranges')

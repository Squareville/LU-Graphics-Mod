"""Bake static create-effect attachments for the same CDClient as the LOT catalog."""
import argparse
import math
import sqlite3
from pathlib import Path

def generate(db, res):
    effects = {}
    for lot, effect, bone in db.execute("""
        SELECT DISTINCT c.id, b.effectName, coalesce(b.boneName,'')
        FROM ComponentsRegistry c JOIN RenderComponent r ON c.component_id=r.id
        JOIN BehaviorEffect b ON b.effectID IN
            (r.effect1,r.effect2,r.effect3,r.effect4,r.effect5,r.effect6)
        WHERE c.component_type=2 AND b.effectType='create'
          AND b.attachToObject=1 AND b.effectName IS NOT NULL
        ORDER BY c.id,b.effectName,b.boneName"""):
        if effect not in effects:
            path = res / 'forkp' / 'effects' / (effect.replace('\\','/')+'.txt')
            effects[effect] = []
            if not path.is_file():
                continue
            name = ''
            for line in path.read_text(encoding='latin1').splitlines():
                key, _, value = line.partition(':')
                if key.strip() == 'EMITTERNAME':
                    name = value.strip()
                elif key.strip() == 'TRANSFORM' and name:
                    try:
                        matrix = list(map(float,value.partition('FACING:')[0].split()))
                    except ValueError:
                        matrix = []
                    if len(matrix)!=16 or not all(map(math.isfinite,matrix)):
                        print('Skipping invalid transform', effect, name)
                    if len(matrix)==16 and all(map(math.isfinite,matrix)):
                        effects[effect].append((name, matrix))
                    name = ''
        for name, matrix in effects[effect]:
            yield '\t'.join([str(lot),name,bone]+[str(v) for v in matrix])

if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('database',type=Path)
    parser.add_argument('res',type=Path)
    args=parser.parse_args()
    with sqlite3.connect(args.database.resolve().as_uri()+'?mode=ro',uri=True) as db:
        Path('Data/Emitters.tsv').write_text(''.join(row+'\n' for row in generate(db,args.res)),encoding='utf8')

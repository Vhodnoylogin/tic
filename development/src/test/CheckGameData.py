"""Check TIC's base game records against locally installed Skyrim.esm files, read only."""
from argparse import ArgumentParser
from pathlib import Path
import mmap
import struct
import subprocess
import zlib

from AutotestScenarios import BrewCase


def records(path):
    """Read EDID and effect links only, in the flat top-level groups used here."""
    groups = {b'MISC', b'WEAP', b'INGR', b'ALCH', b'MGEF', b'SNDR'}
    result = {}
    with path.open('rb') as file, mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as data:
        pos = 0
        while pos < len(data):
            group, size = struct.unpack_from('<4sI', data, pos)
            if group != b'GRUP':
                pos += 24 + size
                continue
            if size < 24 or pos + size > len(data):
                raise ValueError('Invalid ESM group')
            cursor = pos + 24
            pos += size
            label = data[cursor - 16:cursor - 12]
            if label not in groups:
                continue
            while cursor < pos:
                kind, length, flags, form = struct.unpack_from('<4sIII', data, cursor)
                if kind != label or cursor + 24 + length > pos:
                    raise ValueError('Expected a flat group of records')
                chunk = data[cursor + 24:cursor + 24 + length]
                cursor += 24 + length
                if flags & 0x40000:
                    chunk = zlib.decompress(chunk[4:])
                offset, editor, effects = 0, '', []
                while offset < len(chunk):
                    tag, count = struct.unpack_from('<4sH', chunk, offset)
                    offset += 6
                    if offset + count > len(chunk) or tag == b'XXXX':
                        raise ValueError('Unexpected base game record format')
                    if tag == b'EDID':
                        editor = chunk[offset:offset+count].rstrip(b'\0').decode('ascii')
                    elif tag == b'EFID':
                        effects.append(struct.unpack_from('<I', chunk, offset)[0])
                    offset += count
                result[form] = (kind.decode('ascii'), editor, effects)
    return result


def verify_model(executable):
    """Compare every compiled outcome, including both sides of the grade threshold."""
    expected = [(0x1397E, 0x5ACE4, 1, 0x800E4, 0, 0),
                (0x12EB7, 0x5ACE4, 2, 0x800E4, 0, 0)]
    for formula in ('health', 'magicka', 'stamina'):
        case = BrewCase(formula, False)
        first, second = (int(form, 16) for form in case.ingredients)
        liquid = int(case.liquid or '0', 16)
        alternate = int(BrewCase(formula, False, alternate=True).liquid, 16) if formula == 'magicka' else 0
        for form in case.products:
            expected.append((int(form, 16), first, 1, second, liquid, alternate))

    data = subprocess.check_output([str(executable.resolve(strict=True)), '--recipes'],
                                   timeout=10, encoding='ascii')
    actual = [tuple(map(int, row.split())) for row in data.splitlines()]
    if actual != expected:
        raise ValueError(f'Compiled products or costs disagree with playback: {actual!r}')
    print(f'Verified {len(actual)} compiled product IDs and material plans against gameplay fixtures')


def verify(path):
    data = records(path)
    checked = set()

    def require(form, kind, name, needed=()):
        actual_kind, editor, effects = data[form]
        if (actual_kind, editor) != (kind, name):
            raise ValueError(f'{form:06X} expected {kind} {name}, found {actual_kind} {editor}')
        names = {data[effect][1] for effect in effects if data[effect][0] == 'MGEF'}
        if not set(needed) <= names:
            raise ValueError(f'Unexpected effects on {name}')
        checked.add(form)

    require(0x5ACE4, 'MISC', 'IngotIron')
    require(0x800E4, 'MISC', 'LeatherStrips')
    require(0x1397E, 'WEAP', 'IronDagger')
    require(0x12EB7, 'WEAP', 'IronSword')
    for formula, first, second in (('health', 'MountainFlower01Blue', 'Wheat'),
                                   ('magicka', 'MountainFlower01Red', 'BriarHeart'),
                                   ('stamina', 'FireflyThorax', 'AntlersLarge')):
        case = BrewCase(formula, False)
        restore, fortify = ('Restore' + formula.title(), 'Fortify' + formula.title())
        for form, name in zip(case.ingredients, (first, second), strict=True):
            require(int(form, 16), 'INGR', name, ('Alch' + restore, 'Alch' + fortify))
        for form, effect, level in zip(case.products, (restore, restore, fortify, fortify), (1, 2, 1, 2), strict=True):
            require(int(form, 16), 'ALCH', f'{effect}0{level}', ('Alch' + effect,))
    for formula, alternate, name in (('magicka', False, 'FoodWineBottle02'),
                                     ('magicka', True, 'FoodWineBottle02A'), ('stamina', False, 'FoodMead')):
        require(int(BrewCase(formula, False, alternate=alternate).liquid, 16), 'ALCH', name)
    for form, name in {0xF1B18: 'NPCHumanBucketPour', 0xC2433: 'NPCHumanAlchemyTap',
                       0xC2431: 'NPCHumanAlchemyPound', 0xC2432: 'NPCHumanAlchemyStir',
                       0xFB9A8: 'NPCHumanStirPot', 0x3EDC0: 'ITMPotionDownSD',
                       0x40410: 'NPCHumanBlacksmithHammerSD', 0xEA51B: 'NPCHumanBlacksmithRepairHammerSD',
                       0x109E6D: 'NPCHumanBlacksmithForgeQuench', 0x10C646: 'UISmithingCreateGeneric',
                       0xC8C74: 'UIAlchemyCreatePotion'}.items():
        require(form, 'SNDR', name)
    print(f'{path.parent.parent.name}: verified {len(checked)} forms and their recipe effect links')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--model', type=Path, help='Local tic-workshop-tests executable')
    parser.add_argument('masters', type=Path, nargs='*', help='Installed Skyrim.esm files')
    args = parser.parse_args()
    if not args.model and not args.masters:
        parser.error('Supply a workshop test executable or at least one Skyrim.esm')
    if args.model:
        verify_model(args.model)
    for master in args.masters:
        verify(master)

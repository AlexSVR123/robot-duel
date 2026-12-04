"""Fast source-repository checks; no Unreal installation or asset downloads required."""
from pathlib import Path
import ast
import json
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
TEXT = {'.py', '.cpp', '.h', '.inl', '.cs', '.ini', '.json', '.js', '.ps1', '.cmd', '.md', '.yml', '.yaml', '.txt'}
LFS = {'.uasset', '.umap', '.ubulk', '.uexp', '.wav', '.png', '.jpg', '.jpeg', '.tga', '.exr', '.hdr', '.fbx', '.blend'}
GENERATED = {
    'Content/Alesino/FX/NS_AL_Leaves.uasset',
    'Content/RobotDuel/NiagaraFire/NS_RD_FireBurstV1.uasset',
    'Content/RobotDuel/NiagaraFire/NS_RD_FuelJetV1.uasset',
    'Content/RobotDuel/NiagaraFire/NS_RD_SurfaceFireV1.uasset',
    'Content/Winter/FX/NS_FP_Snow.uasset',
    'Content/Winter/FX/NS_FP_Veil.uasset',
}
SECRETS = [
    re.compile(r'gh[pousr]_[A-Za-z0-9]{30,}'),
    re.compile(r'github_pat_[A-Za-z0-9_]{40,}'),
    re.compile(r'AKIA[0-9A-Z]{16}'),
    re.compile(r'-----BEGIN (?:RSA |EC |OPENSSH )?PRIVATE KEY-----'),
    re.compile(r'(?im)^\s*(?:SecurityToken|ApiKey|ClientSecret|Password)\s*=\s*[^\s;#\r\n]+'),
]

# The tactical stand's fair-information rule (docs/TACTICS.md): a policy sees the fight only through the view the stand
# hands it. Its files include nothing but CoreMinimal.h and each other and name nothing that reaches the robots, the world
# or the data. RobotDuel.Tactics.FairInformation checks the same inside the editor.
POLICY_FILES = ['Source/RobotDuel/Public/RobotTacticalPolicy.h', 'Source/RobotDuel/Private/RobotTacticalPolicy.cpp']
POLICY_INCLUDES = {'CoreMinimal.h', 'RobotTacticalPolicy.h'}
POLICY_FORBIDDEN = re.compile(r'ARobotPawn|ARobotAIController|ARobotDuelGameMode|URobotCombatSubsystem|URobotDuelDataSubsystem|'
                              r'FRobotDuelData|FRobotTacticalTruth|RobotPerception|UWorld|GetWorld|TActorIterator|UGameplayStatics|'
                              r'GEngine|GWorld|FindObject|PilotHp|Health01')


def code_only(text):
    """The source without comments and string literals."""
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"', ' ', text, flags=re.S)


def check_fair_information(errors):
    for name in POLICY_FILES:
        path = ROOT / name
        if not path.is_file():
            errors.append(f'{name}: tactical policy file missing')
            continue
        text = path.read_text(encoding='utf-8-sig')
        for include in re.findall(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', text, flags=re.M):
            if include not in POLICY_INCLUDES:
                errors.append(f'{name}: a tactical policy may include only CoreMinimal.h and RobotTacticalPolicy.h, not {include}')
        for hit in sorted(set(POLICY_FORBIDDEN.findall(code_only(text)))):
            errors.append(f'{name}: a tactical policy may not reach {hit}; it sees the fight only through FRobotTacticalView')


# The progression wall (docs/PROFILE.md): a robot's power lives only inside a match, and the saved pilot profile is
# progress and display. Only the files below may name the profile, each for the reason given. A file that decides a fight
# (FIGHT_FILES) may never join the list, and it may call a function that reads the profile only when the function is a
# bridge listed in PROFILE_BRIDGES with what it hands over. Paths are relative to Source/RobotDuel.
PROFILE_NAMES = re.compile(r'\b(?:FRobotProfile|FRobotProfileStore|URobotProfileSubsystem|ERobotProfileLoad)\b')
PROFILE_HEADER = re.compile(r'(?:^|/)RobotProfile(?:\.generated)?\.h$')
PROFILE_READ = re.compile(r'\bURobotProfileSubsystem\b|\bFRobotProfileStore\s*::\s*Load\b')
PROFILE_USERS = {
    'Public/RobotProfile.h': 'the profile itself',
    'Private/RobotProfile.cpp': 'the profile itself',
    'Private/RobotProfileTest.cpp': 'test of the profile file',
    'Public/RobotRewards.h': 'experience and rank paid when a match ends',
    'Private/RobotRewards.cpp': 'experience and rank paid when a match ends',
    'Public/RobotMastery.h': 'career mastery per gun and frame',
    'Private/RobotMastery.cpp': 'career mastery per gun and frame',
    'Private/RobotMasteryTest.cpp': 'test of mastery',
    'Public/RobotCodex.h': 'the codex of guns the pilot has built',
    'Private/RobotCodex.cpp': 'the codex of guns the pilot has built',
    'Private/RobotCodexHUD.cpp': 'the codex page',
    'Private/RobotCodexTest.cpp': 'test of the codex',
    'Public/RobotContracts.h': 'contract progress, and which rung against bots the menu may open',
    'Private/RobotContracts.cpp': 'contract progress, and which rung against bots the menu may open',
    'Private/RobotContractsHUD.cpp': 'the contracts page',
    'Private/RobotContractsTest.cpp': 'test of contracts',
    'Public/RobotCampaign.h': 'the bot campaign run: its robot between fights, records and rewards at the end (#132)',
    'Private/RobotCampaign.cpp': 'the bot campaign run: its robot between fights, records and rewards at the end (#132)',
    'Private/RobotCampaignHUD.cpp': 'the campaign page',
    'Private/RobotCampaignTest.cpp': 'test of the bot campaign',
    'Public/RobotGarage.h': 'named robots, looks, match records and saved purchase plans (#131)',
    'Private/RobotGarage.cpp': 'named robots, looks, match records and saved purchase plans (#131)',
    'Private/RobotGarageHUD.cpp': 'the garage page and its name-entry test',
    'Private/RobotGarageTest.cpp': 'test of the garage and its saved profile fields',
    'Public/RobotCosmetics.h': 'worn and earned looks',
    'Private/RobotCosmetics.cpp': 'worn and earned looks',
    'Private/RobotCosmeticsTest.cpp': 'test of cosmetics',
    'Private/RobotGunWear.cpp': "the look of wear on the local player's own guns",
    'Private/RobotHangarHUD.cpp': 'the hangar page',
    'Private/RobotOnlineLobby.cpp': 'the rank shown in a lobby and used to seat players',
}
# Files that decide a fight: damage, armour and guns; aiming, range and heat; shop and economy; AI; robots, input and
# network state; match rules.
FIGHT_FILES = re.compile(r'Robot(?:Combat|Damage|CoreArmor|DynamicArmor|CritZones|PartLock|Ballistics|Blast|Projectile|Laser|'
                         r'Plasma|Rotary|Modules|Perks|Super|Drone|Aim|Weapon(?:Aim|Architecture|Heat|Range|Thermal)|Heat|'
                         r'War|Fusion|Shop|OpeningLoadout|InfantryRewards|Mule|FactoryLane|'
                         r'AIController|TeamBrain|Tactical|Perception|Nav|CoverPlan|DisarmPlan|Vision|VisualMemory|FoliageSight|'
                         r'Pawn|PlayerController|Net|OnlineMatch|OnlineWar|'
                         r'DuelGameMode|DuelData|DuelTypes|SectorControl|TeamTable|Rematch|TestDuel|BotMatch|Simulation)')
PROFILE_BRIDGES = {
    'ARobotDuelGameMode::AwardLocalPlayer': 'adds a finished match to the profile once its result is decided',
    'ARobotPlayerController::PilotRank': 'the rank shown beside a name and used to seat players in a lobby',
    'FRobotCodex::Observe': 'notes the guns the local robot built, for the codex; hands nothing back',
    'FRobotCosmetics::LocalWorn': 'the cosmetic slots this PC wears: looks only',
    'FRobotGarage::Observe': 'copies the local garage name and purchase plan for display, observes purchases and '
                             'records a finished match; changes no fighting numbers or shop transactions',
    'FRobotGarage::LocalRobot': 'the local garage id used to choose its look; no gear or fighting numbers',
    'FRobotGarage::LocalPlate': 'the name and cosmetic kill marks shown on the local robot',
    'FRobotGarage::StepClient': 'steps through garage names and existing presets in the client lobby; sends only '
                                'the chosen preset, name and cosmetic marks to the host',
    'ARobotDuelGameMode::EndCampaign': 'runs only for bot campaign fights, when the menu opens: puts the match setup back and '
                                       'settles a campaign fight left before its end as lost; hands nothing to a fight',
    'ARobotDuelGameMode::FinishCampaignFight': 'runs only for bot campaign fights against bots, once the result is decided: '
                                               'gives the run the robot as the fight left it, or ends and pays the run; '
                                               'hands nothing back to the fight',
}
NOT_A_TYPE = {'return', 'else', 'do', 'throw', 'co_return', 'case'}


def function_bodies(code):
    """(name, body) of every function defined at namespace or class level in code_only() text."""
    out, opens, depth = [], [], 0
    for brace in re.finditer(r'[{}]', code):
        if brace.group() == '{':
            name = None
            head = re.sub(r'(?:\s*\b(?:const|override|final|noexcept|mutable)\b)+$', '', code[max(0, brace.start() - 2000):brace.start()].rstrip())
            if not depth and head.endswith(')'):
                level = 0
                for at in range(len(head) - 1, -1, -1):
                    level += {')': 1, '(': -1}.get(head[at], 0)
                    if not level:
                        break
                found = re.search(r'((?:\w+::)*~?\w+)\s*$', head[:at])
                if found and found.group(1).split('::')[-1] not in {'if', 'for', 'while', 'switch', 'catch'}:
                    name = found.group(1)
            opens.append((name, brace.end()))
            depth += name is not None
        elif opens:
            name, start = opens.pop()
            if name:
                depth -= 1
                out.append((name, code[start:brace.start()]))
    return out


def calls(code, function):
    """True when code calls Class::Name: qualified, or for a member of an A/U class also through ->, . or a bare name."""
    owner, name = function.rsplit('::', 1)
    if re.search(rf'\b{owner}\s*::\s*{name}\s*\(', code):
        return True
    if owner[0] not in 'AU':
        return False
    for hit in re.finditer(rf'\b{name}\s*\(', code):
        before = code[:hit.start()].rstrip()
        if before.endswith(('->', '.')):
            return True
        word = re.search(r'(\w+)$', before)
        if not before.endswith('&&') and (before.endswith(('::', '>', '*', '&', '~')) or (word and word.group(1) not in NOT_A_TYPE)):
            continue  # a declaration or definition, or another class's function
        return True
    return False


def check_profile_wall(names, errors):
    source = 'Source/RobotDuel/'
    files = {n[len(source):]: ROOT / n for n in names if n.startswith(source) and Path(n).suffix in {'.h', '.cpp', '.inl'}}
    for name in sorted(PROFILE_USERS):
        if name not in files:
            errors.append(f'{source}{name}: listed in PROFILE_USERS but missing')
        if FIGHT_FILES.match(Path(name).name):
            errors.append(f'{source}{name}: decides a fight and may not be in PROFILE_USERS (docs/PROFILE.md)')
    # Every function of a listed file that reads the profile, or calls one that does: (file, name) -> bodies. A name
    # without a class is a helper of its own file.
    bodies = {}
    for name in sorted(set(PROFILE_USERS) & set(files)):
        if Path(name).stem != 'RobotProfile':
            for function, body in function_bodies(code_only(files[name].read_text(encoding='utf-8-sig'))):
                bodies.setdefault((name, function), []).append(body)
    # What a listed bridge hands over is declared, so a function that only calls bridges is not a new reader.
    reading = {key for key, found in bodies.items() if any(PROFILE_READ.search(b) for b in found)}
    while True:
        more = {(file, f) for (file, f), found in bodies.items() if (file, f) not in reading and any(
            calls(b, r) if '::' in r else file == rf and re.search(rf'(?<![\w:.>]){r}\s*\(', b)
            for b in found for rf, r in reading if r not in PROFILE_BRIDGES)}
        if not more:
            break
        reading |= more
    reading = {f for _, f in reading if '::' in f}
    for name, path in sorted(files.items()):
        if name in PROFILE_USERS:
            continue
        text = path.read_text(encoding='utf-8-sig')
        code = code_only(text)
        named = sorted(set(PROFILE_NAMES.findall(code)) | {i for i in re.findall(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', text, flags=re.M) if PROFILE_HEADER.search(i)})
        fight = FIGHT_FILES.match(path.name)
        for hit in named:
            errors.append(f'{source}{name}: decides a fight and may not name {hit}: power stays inside the match (docs/PROFILE.md)' if fight else
                          f'{source}{name}: names {hit}, but only the files in PROFILE_USERS may read the saved profile; add this file there with its reason (docs/PROFILE.md)')
        if fight:
            for function in sorted(f for f in reading if f not in PROFILE_BRIDGES and calls(code, f)):
                errors.append(f'{source}{name}: calls {function}, which reads the saved profile; a file that decides a fight '
                              'may call only the bridges in PROFILE_BRIDGES (docs/PROFILE.md)')


def main():
    tracked_only = '--tracked-only' in sys.argv
    args = ['git', 'ls-files', '-z']
    if not tracked_only:
        args += ['--cached', '--others', '--exclude-standard']
    names = sorted(set(subprocess.check_output(args, cwd=ROOT).decode('utf-8').split('\0')) - {''})
    errors = []
    for name in names:
        path = ROOT / name
        if not path.is_file():
            errors.append(f'{name}: missing file')
            continue
        if name.split('/')[0] in {'Binaries', 'Intermediate', 'Saved', 'DerivedDataCache', 'work', 'outputs', 'Releases', '.vs'}:
            errors.append(f'{name}: generated or personal directory')
        if '__pycache__' in path.parts or path.name.startswith('.env'):
            errors.append(f'{name}: cache or local environment file')
        if name in GENERATED or name == 'ContentSource/Alesino/reference-alesino-satellite.png':
            errors.append(f'{name}: excluded local/generated resource')
        if path.suffix in TEXT or path.name in {'LICENSE', '.gitignore', '.gitattributes'}:
            try:
                content = path.read_text(encoding='utf-8-sig')
                if any(pattern.search(content) for pattern in SECRETS):
                    errors.append(f'{name}: possible credential (value suppressed)')
                if path.suffix == '.json':
                    json.loads(content)
                if path.suffix == '.py':
                    ast.parse(content, filename=name)
            except (UnicodeError, SyntaxError, ValueError) as exc:
                errors.append(f'{name}: syntax/encoding error ({type(exc).__name__})')
    binary_names = [n for n in names if Path(n).suffix.lower() in LFS and not n.startswith('docs/images/')]
    if binary_names:
        attributes = subprocess.check_output(
            ['git', 'check-attr', '--stdin', '-z', 'filter'], cwd=ROOT,
            input=('\0'.join(binary_names) + '\0').encode('utf-8'),
        ).decode('utf-8').split('\0')
        for offset in range(0, len(attributes) - 1, 3):
            if attributes[offset + 2] != 'lfs':
                errors.append(f'{attributes[offset]}: binary asset is not configured for Git LFS')
    for required in ['RobotDuel.uproject', 'LICENSE', 'THIRD_PARTY_NOTICES.md', 'Content/Maps/Arena.umap', 'Content/Data/RobotDuelData.json']:
        if required not in names:
            errors.append(f'{required}: required project file not versioned')
    check_fair_information(errors)
    check_profile_wall(names, errors)
    if errors:
        print('\n'.join(errors))
        return 1
    locale = subprocess.run([sys.executable, str(ROOT / 'Tools' / 'check_dynamic_locale.py')], cwd=ROOT)
    if locale.returncode != 0:
        return locale.returncode
    print(f'Repository checks passed: {len(names)} files, {len(binary_names)} LFS assets; Python/JSON syntax, credential patterns and the profile wall checked. Unreal build/playtest not performed by this check.')
    return 0

if __name__ == '__main__':
    raise SystemExit(main())

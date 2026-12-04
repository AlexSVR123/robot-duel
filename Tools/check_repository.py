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
    if errors:
        print('\n'.join(errors))
        return 1
    locale = subprocess.run([sys.executable, str(ROOT / 'Tools' / 'check_dynamic_locale.py')], cwd=ROOT)
    if locale.returncode != 0:
        return locale.returncode
    print(f'Repository checks passed: {len(names)} files, {len(binary_names)} LFS assets; Python/JSON syntax and credential patterns checked. Unreal build/playtest not performed by this check.')
    return 0

if __name__ == '__main__':
    raise SystemExit(main())

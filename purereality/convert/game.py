"""A level of a game together with the game's own Blueprints: what exists there, what it is made of, how it moves and what it listens to.
Gives two files: pictures, models and sounds as convert/scene.py writes them, and the logic for dc/game.c.

What belongs to the engine itself stands in tables here: classes with the values their variables have at the start.
(c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import os
import re
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from assets import Loader, PakError, Things, streamed, _copies, _ref_of, _turn_of, movement, skeletal_mesh, static_mesh  # noqa: E402
from montage import Montages  # noqa: E402
from minds import Minds  # noqa: E402
from panes import Panes  # noqa: E402
from scene import Scene  # noqa: E402
from shrink import simpler  # noqa: E402
from sparks import Sparks  # noqa: E402
from blueprint import PARENTS, Class, Variable, zero  # noqa: E402
from bundle import NAME, OTHER, STR, Bundle, Unsupported, quaternion  # noqa: E402
from values import FIELDS, Delegate, Obj, Struct  # noqa: E402

P = struct.pack
# variables of the engine's classes. V R: vector and rotator, 1 behind them: ones. O object, C class, M list of listeners, N name, S text, A list, <...> a structure
NATIVE = {
    "Actor": "bHidden=False CustomTimeDilation=1. InitialLifeSpan=0. RootComponent=O Owner=O Instigator=O Tags=AN bCanBeDamaged=True OnActorBeginOverlap=M OnActorEndOverlap=M OnActorHit=M OnDestroyed=M OnTakeAnyDamage=M OnEndPlay=M",
    "Pawn": "bUseControllerRotationPitch=False bUseControllerRotationYaw=False bUseControllerRotationRoll=False Controller=O AIControllerClass=C AutoPossessAI=1 AutoPossessPlayer=0 BaseEyeHeight=64.",
    "Character": "Mesh=O CharacterMovement=O CapsuleComponent=O bUseControllerRotationYaw=True JumpMaxHoldTime=0. JumpMaxCount=1 JumpKeyHoldTime=0. bPressedJump=False bIsCrouched=False CrouchedEyeHeight=32.",
    "Controller": "Pawn=O ControlRotation=R",
    "PlayerController": "bShowMouseCursor=False bEnableClickEvents=False bEnableMouseOverEvents=False PlayerCameraManager=O InputYawScale=2.5 InputPitchScale=-2.5",
    "PlayerCameraManager": "ViewPitchMin=-89.9 ViewPitchMax=89.9",
    "GameModeBase": "DefaultPawnClass=C PlayerControllerClass=C HUDClass=C GameStateClass=C",
    "SceneComponent": "RelativeLocation=V RelativeRotation=R RelativeScale3D=V1 bVisible=True bHiddenInGame=False ComponentTags=AN",
    "PrimitiveComponent": "OnComponentHit=M OnComponentBeginOverlap=M OnComponentEndOverlap=M bGenerateOverlapEvents=True BodyInstance=O bOwnerNoSee=False bOnlyOwnerSee=False",
    "StaticMeshComponent": "StaticMesh=O", "SkeletalMeshComponent": "SkeletalMesh=O AnimClass=C GlobalAnimRateScale=1. bPauseAnims=False",
    "BoxComponent": "BoxExtent=V32", "SphereComponent": "SphereRadius=32.", "CapsuleComponent": "CapsuleRadius=22. CapsuleHalfHeight=44.",
    "SpringArmComponent": "TargetArmLength=300. SocketOffset=V TargetOffset=V ProbeSize=12. bDoCollisionTest=True bUsePawnControlRotation=False bInheritPitch=True bInheritYaw=True bInheritRoll=True bEnableCameraLag=False bEnableCameraRotationLag=False CameraLagSpeed=10. CameraRotationLagSpeed=10.",
    "CameraComponent": "FieldOfView=90. bUsePawnControlRotation=False AspectRatio=1.777778", "AudioComponent": "OnAudioFinished=M bAllowSpatialization=True Sound=O VolumeMultiplier=1. PitchMultiplier=1. bAutoActivate=True", "ParticleSystemComponent": "Template=O bAutoActivate=True", "DecalComponent": "DecalMaterial=O DecalSize=V128,256,256",
    "WidgetComponent": "WidgetClass=C DrawSize=<Vector2D> Space=0", "ChildActorComponent": "ChildActorClass=C ChildActor=O",
    "MovementComponent": "Velocity=V UpdatedComponent=O",
    "CharacterMovementComponent": "GravityScale=1. MaxStepHeight=45. JumpZVelocity=420. WalkableFloorZ=.71 MaxWalkSpeed=600. MaxWalkSpeedCrouched=300. MaxFlySpeed=600. MaxSwimSpeed=300. MaxAcceleration=2048. BrakingDecelerationWalking=2048. BrakingDecelerationFalling=0. BrakingDecelerationFlying=0. GroundFriction=8. BrakingFrictionFactor=2. FallingLateralFriction=0. AirControl=.05 bOrientRotationToMovement=False bUseControllerDesiredRotation=False RotationRate=R0,360,0 MovementMode=1 CustomMovementMode=0 bWantsToCrouch=False",
    "FloatingPawnMovement": "MaxSpeed=1200. Acceleration=4000. Deceleration=8000.",
    "ProjectileMovementComponent": "Velocity=V1,0,0 InitialSpeed=0. MaxSpeed=0. ProjectileGravityScale=1. bRotationFollowsVelocity=False bShouldBounce=False Bounciness=.6 Friction=.2 bIsHomingProjectile=False HomingTargetComponent=O HomingAccelerationMagnitude=0. OnProjectileStop=M OnProjectileBounce=M",
    "RotatingMovementComponent": "RotationRate=R0,180,0 PivotTranslation=V bRotationInLocalSpace=True",
    "LightComponent": "Intensity=5000. LightColor=<Color>", "PointLightComponent": "AttenuationRadius=1000.", "SpotLightComponent": "OuterConeAngle=44.", "TextRenderComponent": "Text=S", "AIPerceptionComponent": "OnPerceptionUpdated=M OnTargetPerceptionUpdated=M", "PawnSensingComponent": "OnSeePawn=M OnHearNoise=M SensingInterval=.5 bOnlySensePlayers=True",
    "Widget": "Visibility=0 bIsEnabled=True RenderOpacity=1. Slot=O", "TextBlock": "Text=S ColorAndOpacity=<SlateColor>", "ProgressBar": "Percent=0.", "WidgetSwitcher": "ActiveWidgetIndex=0", "Button": "OnClicked=M OnPressed=M OnReleased=M OnHovered=M OnUnhovered=M",
    "Image": "ColorAndOpacity=<LinearColor>", "WidgetAnimation": "OnAnimationStarted=M OnAnimationFinished=M", "AIAsyncTaskBlueprintProxy": "OnSuccess=M OnFail=M", "NavigationPath": "PathPoints=A", "PlayMontageCallbackProxy": "OnCompleted=M OnBlendOut=M OnInterrupted=M OnNotifyBegin=M OnNotifyEnd=M", "LevelStreaming": "bShouldBeLoaded=False bShouldBeVisible=False OnLevelLoaded=M OnLevelUnloaded=M OnLevelShown=M OnLevelHidden=M",
    "AnimInstance": "bUseMultiThreadedAnimationUpdate=False", "PlayerState": "Score=0.",
}
STRUCTS = {
    "Vector2D": "X=0. Y=0.", "IntPoint": "X=0 Y=0", "ParticleSysParam": "Name=N ParamType=0 Scalar=0. Scalar_Low=0. Vector=V Vector_Low=V Color=<Color> Actor=O Material=O", "LinearColor": "R=1. G=1. B=1. A=1.", "Color": "B=255 G=255 R=255 A=255", "SlateColor": "SpecifiedColor=<LinearColor> ColorUseRule=0", "Margin": "Left=0. Top=0. Right=0. Bottom=0.",
    "Transform": "Rotation=R Translation=V Scale3D=V1", "Quat": "X=0. Y=0. Z=0. W=1.", "Key": "KeyName=N", "InputChord": "Key=<Key> bShift=False bCtrl=False bAlt=False bCmd=False", "Timespan": "Ticks=0.", "DateTime": "Ticks=0.",
    "HitResult": "bBlockingHit=False bStartPenetrating=False Time=1. Distance=0. Location=V ImpactPoint=V Normal=V ImpactNormal=V TraceStart=V TraceEnd=V PhysMaterial=O Actor=O Component=O BoneName=N Item=0 FaceIndex=0",
    "AnimNode_TransitionResult": "bCanEnterTransition=False", "AnimNode_BlendSpacePlayer": "X=0. Y=0. Z=0. PlayRate=1. BlendSpace=O InternalTimeAccumulator=0.", "AnimNode_SequencePlayer": "Sequence=O PlayRate=1. InternalTimeAccumulator=0.",
    "AnimNode_AssetPlayerBase": "InternalTimeAccumulator=0.", "BlackboardKeySelector": "SelectedKeyName=N", "SlateBrush": "ImageSize=<Vector2D> Margin=<Margin> TintColor=<SlateColor> ResourceObject=O", "SlateFontInfo": "Size=24", "AIStimulus": "Age=0. ExpirationAge=0. Strength=1. StimulusLocation=V ReceiverLocation=V Tag=N bSuccessfullySensed=True",
}
ENUMS = {
    "EMovementMode": "MOVE_None MOVE_Walking MOVE_NavWalking MOVE_Falling MOVE_Swimming MOVE_Flying MOVE_Custom", "ESlateVisibility": "Visible Collapsed Hidden HitTestInvisible SelfHitTestInvisible",
    "ECollisionEnabled": "NoCollision QueryOnly PhysicsOnly QueryAndPhysics", "ECollisionResponse": "ECR_Ignore ECR_Overlap ECR_Block", "EAutoReceiveInput": "Disabled Player0 Player1 Player2 Player3", "EAutoPossessAI": "Disabled PlacedInWorld Spawned PlacedInWorldOrSpawned",
    "EUMGSequencePlayMode": "Forward Reverse PingPong", "EInputEvent": "IE_Pressed IE_Released IE_Repeat IE_DoubleClick", "EPathFollowingResult": "Success Blocked OffPath Aborted Skipped_DEPRECATED Invalid", "EPathFollowingRequestResult": "Failed AlreadyAtGoal RequestSuccessful", "ESlateColorStylingMode": "UseColor_Specified UseColor_Specified_Link UseColor_Foreground UseColor_Foreground_Subdued",
}
CHANNELS = "WorldStatic WorldDynamic Pawn Visibility Camera PhysicsBody Vehicle Destructible".split()       # then 6 of the engine, then those of the game
PAD = {"Gamepad_FaceButton_Bottom": "A", "Gamepad_FaceButton_Right": "B", "Gamepad_FaceButton_Left": "X", "Gamepad_FaceButton_Top": "Y", "Gamepad_Special_Right": "START", "Gamepad_LeftTrigger": "L", "Gamepad_RightTrigger": "R",
       "Gamepad_LeftShoulder": "L", "Gamepad_RightShoulder": "R", "Gamepad_DPad_Up": "UP", "Gamepad_DPad_Down": "DOWN", "Gamepad_DPad_Left": "LEFT", "Gamepad_DPad_Right": "RIGHT", "LeftMouseButton": "R", "RightMouseButton": "L",
       "SpaceBar": "A", "Enter": "START", "Escape": "START", "E": "Y", "F": "X", "LeftShift": "B", "LeftControl": "B", "Up": "UP", "Down": "DOWN", "Left": "LEFT", "Right": "RIGHT"}
BUTTONS = {b: i for i, b in enumerate("A B X Y START L R UP DOWN LEFT RIGHT".split())}
SECOND = "XYBAR"                                # with START held; dc/game.c knows this order
KEYS_LIKE_A_STICK = {"W": (17, 1), "S": (17, -1), "D": (16, 1), "A": (16, -1), "Up": (17, 1), "Down": (17, -1), "Right": (16, 1), "Left": (16, -1)}     # for games that know no pad
AXES = {"Gamepad_LeftX": 16, "Gamepad_LeftY": 17, "Gamepad_RightX": 18, "Gamepad_RightY": 19, "Gamepad_LeftTriggerAxis": 20, "Gamepad_RightTriggerAxis": 21}
NONE_ = 0xFFFF


def said(text):
    """The variables a line of the tables above describes: (Variable, value)"""
    out = []
    for x in text.split():
        name, _, v = x.partition("=")
        if v[0] in "VR" and not v[1:2].isalpha():
            n = [float(y) for y in v[1:].split(",")] if v[1:] else [0.0]
            kind = "Vector" if v[0] == "V" else "Rotator"
            out.append((Variable(name, "StructProperty", 0, kind), Struct(kind, dict(zip(FIELDS[kind], n * 3 if len(n) == 1 else n)))))
        elif v[0] == "<":
            white = {"Color": 255, "LinearColor": 1.0}.get(v[1:-1])
            out.append((Variable(name, "StructProperty", 0, v[1:-1]), Struct(v[1:-1], dict.fromkeys("BGRA" if white == 255 else "RGBA", white)) if white else None))
        elif v in ("O", "C", "M", "N", "S", "AN", "A"):
            kind, value = {"O": ("ObjectProperty", None), "C": ("ClassProperty", None), "M": ("MulticastDelegateProperty", []), "N": ("NameProperty", "None"), "S": ("TextProperty", ""), "A": ("ArrayProperty", []), "AN": ("ArrayProperty", [])}[v]
            out.append((Variable(name, kind, 0, "NameProperty" if v == "AN" else ""), value))
        elif v in ("True", "False"):
            out.append((Variable(name, "BoolProperty", 0, ""), v == "True"))
        else:
            out.append((Variable(name, "FloatProperty" if "." in v else "IntProperty", 0, ""), float(v) if "." in v else int(v)))
    return out


def hull(points):
    """The triangles around some points, looking outwards"""
    q = np.unique(np.round(np.asarray(points, float), 3), axis=0)
    if len(q) > 40:                             # those that stand out most in many directions
        k = np.arange(120) + .5
        a, z = np.pi * (1 + 5 ** .5) * k, 1 - 2 * k / 120
        way = np.stack([np.cos(a) * np.sqrt(1 - z * z), np.sin(a) * np.sqrt(1 - z * z), z], 1)
        q = q[np.unique((q @ way.T).argmax(0))[:40]]
    if len(q) < 4:
        return np.zeros((0, 3, 3))
    i, j, k = np.array([(a, b, c) for a in range(len(q)) for b in range(a + 1, len(q)) for c in range(b + 1, len(q))]).T
    n = np.cross(q[j] - q[i], q[k] - q[i])
    size = np.linalg.norm(n, axis=1)
    keep = size > 1e-3
    n, at = n[keep] / size[keep, None], q[i[keep]]
    d = (n * at).sum(1)
    side = n @ q.T - d[:, None]
    e = 1e-3 * max(1.0, float(np.ptp(q, 0).max()) / 10)
    out, seen = [], set()
    for sign in (1, -1):
        for m in np.nonzero((side * sign < e).all(1))[0]:
            on = frozenset(np.nonzero(np.abs(side[m]) < e)[0])
            if on in seen or len(on) < 3:
                continue
            seen.add(on)
            p, w = q[sorted(on)], n[m] * sign
            u = p[1] - p[0]
            u /= np.linalg.norm(u)
            v, c = np.cross(w, u), p.mean(0)
            p = p[np.argsort(np.arctan2((p - c) @ v, (p - c) @ u))]
            out += [(p[0], p[a], p[a + 1]) for a in range(1, len(p) - 1)]
    return np.array(out).reshape(-1, 3, 3)


BOX = np.array([[x, y, z] for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)], float)


def merged(old, new):
    """Structures of the more special object say only what differs"""
    if isinstance(old, Struct) and isinstance(new, Struct) and old.kind == new.kind and new.kind not in FIELDS:
        return Struct(new.kind, {**old.f, **{k: merged(old.f.get(k), v) for k, v in new.f.items()}})
    return new


class Matters:
    """What hits what, from the settings of the engine and of the game"""

    def __init__(self, source):
        self.names, self.start, self.profiles = {n: i for i, n in enumerate(CHANNELS)}, [2] * 32, {}
        texts = []
        for end in ("engine/config/baseengine.ini", "config/defaultengine.ini"):
            texts += [source.read(n).decode("utf-8", "replace") for n in source.entries if n.replace("\\", "/").lower().endswith(end)]
        answer = {"ECR_Ignore": 0, "ECR_Overlap": 1, "ECR_Block": 2}
        self.rays, self.kinds, more = [3, 4], [0, 1, 2, 5, 6, 7], {}      # the channels as the functions of the engine count them: those for rays, those of things
        for t in texts:
            for channel, kind in re.findall(r"^\+?DefaultChannelResponses=\(Channel=ECC_GameTraceChannel(\d+),.*?bTraceType=(\w+)", t, re.M):
                more[int(channel)] = kind.lower() == "true"
        for channel, is_ray in sorted(more.items()):
            (self.rays if is_ray else self.kinds).append(13 + channel)
        for t in texts:
            for channel, name, how in re.findall(r"^\+?DefaultChannelResponses=\(Channel=ECC_GameTraceChannel(\d+),.*?Name=\"?(\w+)\"?.*?DefaultResponse=(\w+)", t, re.M):
                self.names[name], self.start[13 + int(channel)] = 13 + int(channel), answer.get(how, 2)
        for t in texts:
            for line in re.findall(r"^\+?Profiles=\((.*)\)", t, re.M):
                say = lambda k: (re.search(k + r"=\"?(\w+)", line) or (0, ""))[1]
                on = {"NoCollision": 0, "QueryOnly": 1, "PhysicsOnly": 2, "QueryAndPhysics": 3}.get(say("CollisionEnabled"), 3)
                how = list(self.start)
                for c, r in re.findall(r"Channel=\"?(\w+)\"?,\s*Response=(\w+)", line):
                    if c in self.names:
                        how[self.names[c]] = answer.get(r, 2)
                self.profiles[say("Name")] = on, self.names.get(say("ObjectTypeName"), 0), how
        self.profiles.setdefault("BlockAll", (3, 0, list(self.start)))
        self.profiles.setdefault("BlockAllDynamic", (3, 1, list(self.start)))
        self.profiles.setdefault("NoCollision", (0, 0, [0] * 32))
        self.profiles.setdefault("OverlapAllDynamic", (1, 1, [1] * 32))
        self.profiles.setdefault("Trigger", (1, 1, [1] * 3 + [0] + [1] * 28))
        self.profiles.setdefault("Pawn", (3, 2, [2, 2, 2, 0] + [2] * 28))
        self.profiles.setdefault("CharacterMesh", (1, 2, [2, 2, 0, 0, 2, 2, 2, 2] + [2] * 24))
        self.profiles.setdefault("InvisibleWall", (3, 0, [2, 2, 2, 0] + [2] * 28))

    def of(self, body, usual):
        """body: the BodyInstance or None -> how it takes part, what it is, whom it blocks and whom it only notices"""
        name = body.f.get("CollisionProfileName", usual) if body else usual
        on, kind, how = self.profiles.get(name, self.profiles.get(usual) if name != "Custom" else self.profiles[usual])
        how = list(how)
        if body and name == "Custom":
            on, kind = 3, self.profiles[usual][1]
            how = list(self.start)
            on = {"NoCollision": 0, "QueryOnly": 1, "PhysicsOnly": 2, "QueryAndPhysics": 3}.get(str(body.f.get("CollisionEnabled", "")).rsplit("::", 1)[-1], self.profiles[usual][0])
            kind = self.channel(body.f["ObjectType"]) if "ObjectType" in body.f else kind
            for r in body.f.get("CollisionResponses", Struct("", {})).f.get("ResponseArray", []):
                if r.f.get("Channel") in self.names:
                    how[self.names[r.f["Channel"]]] = {"ECR_Ignore": 0, "ECR_Overlap": 1}.get(str(r.f.get("Response")).rsplit("::", 1)[-1], 2)
        return on, kind, sum(1 << i for i, h in enumerate(how) if h == 2), sum(1 << i for i, h in enumerate(how) if h == 1)

    def channel(self, s):
        s = str(s).rsplit("::", 1)[-1]
        if m := re.fullmatch(r"ECC_GameTraceChannel(\d+)", s):
            return 13 + int(m[1])
        return self.names.get(s.removeprefix("ECC_"), 0)


def outermost(q):
    """Order of points: first those that lie farthest out in some direction (outermost.most of them)"""
    k = np.arange(96) + .5
    z, a = 1 - k / 48, k * np.pi * (1 + 5 ** .5)
    w = np.sqrt(1 - z * z)
    d = np.concatenate([np.stack([np.cos(a) * w, np.sin(a) * w, z], 1), np.eye(3), -np.eye(3)])
    first = np.unique(np.argmax(q @ d.T, axis=0)) if len(q) > 48 else np.arange(len(q))
    outermost.most = len(first)
    return np.concatenate([first, np.setdiff1d(np.arange(len(q)), first)])


def near_together(tris):
    """Triangles in an order in which each 8, and each 64, are near each other: the runtime asks for their boxes first"""
    mid, out, todo = tris.mean(1), [], [np.arange(len(tris))]
    while todo:
        k = todo.pop()
        if len(k) <= 8:
            out.append(k)
            continue
        half = 8
        while half * 2 < len(k):
            half *= 2
        k = k[np.argsort(mid[k][:, np.argmax(np.ptp(mid[k], axis=0))], kind="stable")]
        todo += [k[half:], k[:half]]
    return tris[np.concatenate(out)] if out else tris


class Game(Sparks, Panes, Minds, Montages, Bundle):
    def __init__(self, loader: Loader, path, size=512, triangles=1200, figure=1400, pawn=None, copies=350):
        self.loader, self.path, self.things, self.notes, self.made = loader, path, Things(loader), [], {}
        self.scene = Scene(loader, size, triangles)
        self.copies, self.figure_triangles, self.matters, self.level = copies, figure, Matters(loader.source), {}
        self.values_, self.solids, self.solid_no, self.models, self.figures, self.machines, self.waves = {}, [], {}, {}, {}, {}, {}
        self.lists, self.enums, self.wanted, self.queue, self.found = {}, {k: {n: i for i, n in enumerate(v.split())} for k, v in ENUMS.items()}, {}, [], []
        self.again = []                         # which sounds begin again at the end
        self.trees, self.montages, self.effects, self.clothes, self.dressing, self.changing = {}, {}, {}, {}, {}, set()
        self.native("Object")                   # number 0: what is nothing more special
        self.settings()
        self.l = loader.load(path)
        self.together()
        self.mode = self._mode(pawn)
        for c in [*[c for q in self.per for c in q[1].classes.values()], *[c for q in self.per for _, _, c in q[2]], *self.mode.values(), *loader.logic.values()]:
            self.want(c)
        for t in self.ini:
            for m in re.findall(r"^GameInstanceClass=\"?(/Game[^\s\".]+)", t, re.M):
                file = self.loader.find(m)
                for c in self.loader.load(file).classes.values() if file else ():
                    self.want(c)
        if len(self.per) > 1:
            self.native("LevelStreaming")
        while self.queue:
            self._walk(self.queue.pop(0))
        for c in self.found:
            top = c
            while isinstance(top.parent, Class):
                top = top.parent
            if isinstance(top.parent, str) and top.package:
                top.parent = self.native(top.parent)
            faces = [x for x in self.found if x.is_a("Interface") and x is not c and x.functions]
            l = c.package
            for i in range(1, len(l.package.exports) + 1):
                if l.kind(i).endswith("Component") or c.is_a("UserWidget") and l.package.exports[i - 1].outer and l.kind(l.package.exports[i - 1].outer) == "WidgetTree":
                    if not isinstance(l.object(i).cls, Class) or not l.object(i).cls.package:
                        self.native(l.kind(i))
            said = self.promised(c)
            c.interfaces = said if said is not None else [x.name for x in faces if all(c.find(n) for n in x.functions if not n.startswith("Execute"))]
        for _, l, actors, parts_of, _ in self.per:
            for i, *_ in actors:
                for k in parts_of.get(i, []):
                    if l.kind(k).endswith("Component"):
                        self.native(l.kind(k))
        for n in ("PlayMontageCallbackProxy", "Actor", "PlayerController", "PlayerCameraManager", "CharacterMovementComponent", "WidgetAnimation", "AIAsyncTaskBlueprintProxy", "NavigationPath", "ParticleSystemComponent", "DecalComponent"):
            self.native(n)
        super().__init__([*self.made.values(), *self.found], self.fields)
        self._numbers()

    @staticmethod
    def promised(c):
        """The interfaces a class says it has: they stand at the end of it. None: not found there"""
        if not c.package:
            return None
        out = []
        for x in c.chain():
            if not isinstance(x, Class) or not x.package:
                break
            p = x.package.package
            b = x.package.body(next(i for i, e in enumerate(p.exports, 1) if e.name == x.name))
            end = len(b) - 20               # then: a truth, a name, a truth, the object with the usual values
            at = struct.unpack_from("<i", b, len(b) - 4)[0] if end > 0 else 0
            if not 0 < at <= len(p.exports) or not p.exports[at - 1].name.startswith("Default__"):
                return None
            for n in range(min(40, (end - 4) // 12), -1, -1):     # the most that fit: the end of a longer list looks like a shorter one
                if struct.unpack_from("<i", b, end - 12 * n - 4)[0] == n:
                    rows = [struct.unpack_from("<iii", b, end - 12 * k) for k in range(n, 0, -1)]
                    if all(r[0] and -len(p.imports) <= r[0] <= len(p.exports) and r[1] >= 0 and r[2] in (0, 1) for r in rows):
                        out += [p.name_of(r[0]) for r in rows]
                        break
            else:
                return None
        return out

    def own_code(self):
        """Functions that these classes call and that the game has in C++, without those that were written again"""
        from logic import ENGINE_MODULES
        out = {}
        for c in self.found:
            p = c.package.package
            for i in p.imports:
                if i.kind == "Function" and i.outer < 0 and i.name in self.natives:
                    module = p.module(i)
                    if module.startswith("/Script/") and module.split("/")[-1] not in ENGINE_MODULES:
                        out[f"{p.name_of(i.outer)}.{i.name}"] = 1
        return list(out)

    def note(self, s):
        if s not in self.notes:
            self.notes.append(s)

    # ------------------------------------------------------------ classes
    def native(self, name):
        """A class of the engine with the variables that are known, or that a Blueprint asks for"""
        if name not in self.made:
            c = self.made[name] = Class(name, PARENTS.get(name, "Object" if name != "Object" else None), None)
            up = [x for x in c.chain()]
            for x in reversed([x.name if isinstance(x, Class) else x for x in up]):
                for v, d in said(NATIVE.get(x, "")):
                    c.variables[v.name] = v
                    if d not in (None, []):
                        c.defaults[v.name] = d
                for n, (kind, detail) in self.wanted.get(x, {}).items():
                    c.variables.setdefault(n, Variable(n, kind, 0, detail))
        return self.made[name]

    def want(self, c):
        for x in c.chain() if isinstance(c, Class) else ():
            if isinstance(x, Class) and x.package and x not in self.found:
                self.found.append(x)
                self.queue.append(x)

    def _walk(self, c):
        """Which classes and which variables of the engine this class uses"""
        p = c.package
        table = p.package.imports

        def see(o):
            if isinstance(o, Obj):
                if isinstance(o.vars.get("#class"), Class):
                    self.want(o.vars["#class"])
                elif str(o.cls) == "AnimMontage":
                    self.montage(o)
                elif str(o.cls) == "BehaviorTree":
                    self.behaviour(o)
                elif isinstance(o.cls, Class) and o.cls.package and o.name.startswith("Default__"):
                    self.want(o.cls)                    # a library of the game
            elif isinstance(o, Struct):
                for x in o.f.values():
                    see(x)
            elif isinstance(o, list):
                for x in o:
                    see(x)

        def op(x):
            if hasattr(x, "args"):
                for q in x.args:
                    if type(q).__name__ == "Prop" and x.name in ("InstanceVariable", "DefaultVariable") and q.owner < 0:
                        i = next((i for i in table if i.name == q.name and i.outer == q.owner), None)
                        self.wanted.setdefault(p.package.name_of(q.owner), {})[q.name] = (i.kind if i else "ObjectProperty", "")
                    if type(q).__name__ == "Ref" and x.name == "ObjectConst":
                        see(p.object(q))
                    op(q)
            elif isinstance(x, (list, tuple)):
                for q in x:
                    op(q)
        for f in c.functions.values():
            for x in f.ops.values():
                op(x)
        see(list(c.defaults.values()))
        for i in range(1, len(p.package.exports) + 1):
            if isinstance(p.object(i).cls, Class) and p.object(i).cls.package and p.object(i).cls.is_a("UserWidget"):
                self.want(p.object(i).cls)              # a widget inside another
            if p.kind(i).endswith("Component") or p.kind(i) in ("WidgetTree",):
                see(list(self.values(p.name, i).values()))

    def fields(self, name):
        if name in STRUCTS:
            return said(STRUCTS[name])
        for f in self.loader.ends.get(name.lower(), []):
            l = self.loader.load(f)
            for i, e in enumerate(l.package.exports, 1):
                if l.kind(i) == "UserDefinedStruct" and e.name == name:
                    return [(v, zero(v) if v.kind != "StructProperty" or v.detail in FIELDS else None) for v in l._variables(i, [n for n, x in enumerate(l.package.exports, 1) if x.outer == i], len(l.body(i)), name)]
        return None

    def number(self, s):
        """Enum::Value -> number"""
        kind, _, v = s.rpartition("::")
        if kind not in self.enums:
            self.enums[kind] = {}
            for f in self.loader.ends.get(kind.lower(), []):
                l = self.loader.load(f)
                for i, e in enumerate(l.package.exports, 1):
                    if l.kind(i) == "UserDefinedEnum" and e.name == kind:
                        b, n = l.body(i), len(l.package.names)
                        l.tagged(b)
                        for at in range(l.end, len(b) - 4):     # a list of names with their numbers
                            k = struct.unpack_from("<i", b, at)[0]
                            for each, form in ((9, "<iiB"), (16, "<iiq")):
                                if 0 < k < 256 and at + 4 + k * each <= len(b):
                                    rows = [struct.unpack_from(form, b, at + 4 + j * each) for j in range(k)]
                                    if all(0 <= r[0] < n and l.package.names[r[0]].startswith(kind) for r in rows):
                                        self.enums[kind] = {(l.package.names[r[0]] + (f"_{r[1] - 1}" if r[1] else "")).rpartition("::")[2]: r[2] for r in rows}
        if v not in self.enums[kind]:
            if v.isdigit():
                return int(v)
            self.note(f"value {s}: number not known, 0 instead")
        return self.enums[kind].get(v, 0)

    def fit(self, v, value):
        k = v.kind.removesuffix("Property")
        if isinstance(value, str) and (k in ("Byte", "Enum") or k == "Int" and "::" in value):
            return self.number(value) if value != "None" else 0
        if isinstance(value, str) and k == "Array" and v.detail in ("ByteProperty", "EnumProperty"):
            return 0
        if isinstance(value, Obj):
            c = value.cls.name if isinstance(value.cls, Class) else str(value.cls)
            if value not in self.level and not value.vars.get("#class") and (c.endswith("Component") or c in ("SCS_Node", "Function", "StructProperty")):
                return None                     # parts are made when the whole is
        if isinstance(value, Struct) and value.kind == "SoftObjectPath":
            return None
        if isinstance(value, Struct) and value.kind == "Transform" and value.f["Rotation"].kind == "Quat":
            q = value.f["Rotation"].f
            turn = quaternion(q.get("X", 0), q.get("Y", 0), q.get("Z", 0), q.get("W", 1))
            return Struct("Transform", {**value.f, "Rotation": Struct("Rotator", dict(zip(("Pitch", "Yaw", "Roll"), turn)))})
        return value

    def code(self, f):
        try:
            return super().code(f)
        except (Unsupported, KeyError) as e:
            self.note(f"does nothing: {f}: {e}")
            return b"\x53", []

    # -------------------------------------------------------------- things
    def values(self, path, i, deep=0) -> dict:
        """name -> value, with what the templates say"""
        if (path, i) not in self.values_:
            l = self.loader.load(path)
            e, out = l.package.exports[i - 1], {}
            try:
                up = self.things.above(path, i) if deep < 8 else None
                out = dict(self.values(*up, deep + 1)) if up else {}
            except PakError:
                pass
            for k, v in l.tagged(l.body(i)).items():
                out[k] = merged(out.get(k), v)
            self.values_[path, i] = out
        return self.values_[path, i]

    @staticmethod
    def at(l, o):
        """Number of an object in this package, or 0"""
        if not hasattr(l, "numbers"):
            l.numbers = {l.object(i): i for i in range(1, len(l.package.exports) + 1)}
        return l.numbers.get(o, 0)

    def home(self, o):
        """(package, name) of an object among the values, or None"""
        if o is None:
            return None
        l = self.loader.packages.get(o.outer)
        if l is not None:
            return o.outer, o.name
        file = self.loader.find(o.outer) if isinstance(o.outer, str) else None
        return (file, o.name) if file else None

    def refs(self, l, value):
        return [self.home(o) for o in value or []]

    def _mode(self, pawn):
        """The game mode of this level with the classes it names"""
        l, name = self.l, None
        for i in range(1, len(l.package.exports) + 1):
            if l.kind(i) == "WorldSettings":
                o = self.values(self.path, i).get("DefaultGameMode")
                name = o.vars.get("#class") if isinstance(o, Obj) else None
        if not isinstance(name, Class):
            m = [re.search(r"^GlobalDefaultGameMode=\"?([^\s\"]+)", t, re.M) for t in self.ini if "GlobalDefaultGameMode" in t]
            m = [x[1] for x in m if x and x[1].startswith("/Game")]
            file = self.loader.find(m[-1].rsplit(".", 1)[0]) if m else None
            name = next(iter(self.loader.load(file).classes.values()), None) if file else None
        out, values = {}, {}
        for c in reversed(list(name.chain())) if isinstance(name, Class) else ():
            if isinstance(c, Class):
                values.update(c.defaults)
        if isinstance(name, Class):
            out["mode"] = name
        for k, v in (("pawn", "DefaultPawnClass"), ("controller", "PlayerControllerClass"), ("hud", "HUDClass")):
            o = values.get(v)
            c = o.vars.get("#class") if isinstance(o, Obj) else None
            if isinstance(c, Class):
                out[k] = c
        if pawn:
            out["pawn"] = pawn
        return out

    def settings(self):
        """Which button does what"""
        s = self.loader.source
        self.ini = [s.read(n).decode("utf-8", "replace") for n in s.entries if n.replace("\\", "/").lower().endswith(("config/defaultengine.ini", "config/defaultinput.ini", "config/defaultgame.ini"))]
        self.actions, self.axes, self.mouse, alone = {}, {}, {}, []
        for t in self.ini:
            for n, k in re.findall(r"^\+?ActionMappings=\(ActionName=\"?([^\",]+)\"?,.*?Key=(\w+)", t, re.M):
                if k in PAD:
                    self.actions.setdefault(n, []).append((k.startswith("Gamepad"), BUTTONS[PAD[k]]))
                elif k != "None" and n not in alone:
                    alone.append(n)
            for n, a, b in re.findall(r"^\+?AxisMappings=\(AxisName=\"?([^\",]+)\"?,(.*?(?:Key|Scale)=[^,)]+),(.*?)\)", t, re.M):
                k, by = re.search(r"Key=(\w+)", a + "," + b)[1], float(re.search(r"Scale=([-\d.]+)", a + "," + b)[1])
                if k in AXES or k in PAD:
                    self.axes.setdefault(n, {})[AXES.get(k, BUTTONS.get(PAD.get(k)))] = by
                elif k in KEYS_LIKE_A_STICK:
                    axis, sign = KEYS_LIKE_A_STICK[k]
                    self.mouse.setdefault(n, {})[axis] = by * sign
                elif k in ("MouseX", "MouseY"):
                    self.mouse.setdefault(n, {})[AXES["Gamepad_RightX" if k == "MouseX" else "Gamepad_RightY"]] = by
        taken = {b for keys in self.actions.values() for real, b in keys if real}
        for n, keys in list(self.actions.items()):      # two keys that are the same button here, such as shift and control
            if not any(real for real, _ in keys):
                left = [k for k in keys if k[1] not in taken]
                taken |= {b for _, b in left}
                self.actions[n] = left
                if not left:
                    del self.actions[n]
                    alone.append(n)
        for n, keys in self.actions.items():    # what the game itself says about a pad counts more
            pad = [b for real, b in keys if real]
            self.actions[n] = sum(1 << b for b in set(pad or [b for _, b in keys]))
        for n, keys in self.axes.items():       # with a stick the digital pad is free to look around
            if any(k >= 16 for k in keys):
                self.axes[n] = {k: by for k, by in keys.items() if k >= 16}
        free = [b for b in ("X", "Y", "B", "R", "L", "A") if not any(m >> BUTTONS[b] & 1 for m in self.actions.values()) and not any(BUTTONS[b] in k for k in self.axes.values())]
        second = []
        for n in alone:                         # keys nobody has thought of on a pad
            if n not in self.actions and free:
                self.actions[n] = 1 << BUTTONS[free[0]]
                self.note(f"{n}: button {free.pop(0)}")
            elif n not in self.actions and len(second) < len(SECOND):       # start held down gives the others a second meaning
                second.append(n)
                self.actions[n] = 1 << len(BUTTONS) + len(second) - 1
                self.note(f"{n}: START held and {SECOND[len(second) - 1]}")
            elif n not in self.actions:
                self.note(f"{n}: no button left")

    # -------------------------------------------------------------- level
    def together(self):
        """This level and those it loads while it runs, one after the other"""
        self.per, self.titles, self.at_once, todo, seen = [], [], [], [(self.path, self.path.rsplit("/", 1)[-1].rsplit(".", 1)[0], np.eye(4), True)], set()
        while todo:                             # in the same order as level() of assets.py
            path, name, at, on = todo.pop(0)
            if path in seen:
                continue
            seen.add(path)
            self.path, self.l = path, self.loader.load(path)
            self.__dict__.pop("known", None)
            self._actors()
            self.per.append((self.path, self.l, self.actors, self.parts_of, self.script))
            self.titles.append(name)
            self.at_once.append(on)
            if not np.allclose(at, np.eye(4)):
                self.note(f"level {name}: its things that move stand where they were made, not where it is put")
            todo += [(there, n, at @ m, q) for there, n, m, q in streamed(self.loader, path) if there]
        self.turn(0)

    def turn(self, k):
        self.path, self.l, self.actors, self.parts_of, self.script = self.per[k]

    def _actors(self):
        """What of the level is more than a thing that stands around"""
        l, p = self.l, self.l.package
        self.actors, self.parts_of, script = [], {}, None
        inside = {i for i in range(1, len(p.exports) + 1) if l.kind(i) == "Level"}
        for i, e in enumerate(p.exports, 1):
            if e.outer > 0:
                self.parts_of.setdefault(e.outer, []).append(i)
        for i, e in enumerate(p.exports, 1):
            if e.outer not in inside:
                continue
            c = l.object(i).cls
            if isinstance(c, Class):
                self.actors.append((i, e.name, c))
            elif PARENTS.get(c) in ("TriggerBase",) or c in ("CameraActor", "CineCameraActor", "TargetPoint", "PlayerStart", "TriggerVolume", "SkeletalMeshActor", "KillZVolume", "Note", "Emitter", "DecalActor") or c == "StaticMeshActor" and self._told(i):
                self.actors.append((i, e.name, self.native(c)))
        self.script = next((i for i, _, c in self.actors if c.is_a("LevelScriptActor")), None)

    def _told(self, i):
        """whether somebody may ask for this actor: it can move, or the script of the level knows it"""
        if not hasattr(self, "known"):
            self.known = set()
            l = self.l
            for k, e in enumerate(l.package.exports, 1):
                if isinstance(l.object(k).cls, Class) or e.name.startswith("Default__"):
                    for v in l.tagged(l.body(k)).values():
                        for o in v if isinstance(v, list) else [v]:
                            if isinstance(o, Obj):
                                self.known.add(o)
        root = self.values(self.path, i).get("StaticMeshComponent")
        moves = next((self.values(self.path, k).get("Mobility") for k in self.parts_of.get(i, []) if self.l.object(k) is root), None)
        return self.l.object(i) in self.known or str(moves).endswith("Movable")

    def _numbers(self):
        """Every object of the level that a variable may name"""
        n = 0
        self.orders = []
        for k in range(len(self.per)):
            self.turn(k)
            n = self._numbers_of(n)
        self.turn(0)

    def _numbers_of(self, n):
        self.orders.append([])
        for i, name, c in self.actors:
            v = self.values(self.path, i)
            comps = [k for k in self.parts_of.get(i, []) if self.l.kind(k).endswith("Component") and self.l.kind(k) != "TimelineComponent"]
            own = [k for k in comps if isinstance(self.l.object(k), Obj)]
            self.orders[-1].append((i, name, c, own, v))
            for o in [self.l.object(i), *map(self.l.object, own)]:
                self.level[o] = n
                n += 1
        return n

    # --------------------------------------------------------------- parts
    def usual(self, kind, c):
        if kind == "CapsuleComponent" and c.is_a("Character"):
            return "Pawn"
        if kind == "SkeletalMeshComponent" and c.is_a("Character"):
            return "CharacterMesh"
        if c.is_a("TriggerBase") or c.is_a("Volume") and not c.is_a("BlockingVolume"):
            return "Trigger"
        if kind in ("StaticMeshComponent", "InstancedStaticMeshComponent"):
            return "BlockAllDynamic" if not c.is_a("StaticMeshActor") else "BlockAll"
        if kind == "BrushComponent":
            return "InvisibleWall"
        return "OverlapAllDynamic" if PARENTS.get(kind) in ("ShapeComponent", "SphereComponent") else "NoCollision"

    def solid(self, ref):
        """Number of the simple shape of a model, or -1. Its triangles in the space of the model"""
        if ref not in self.solid_no:
            out = np.zeros((0, 3, 3))
            try:
                l = self.loader.load(ref[0])
                mesh = next((i for i, e in enumerate(l.package.exports, 1) if e.name == ref[1] and l.kind(i) == "StaticMesh"), 0)
                body = self.values(ref[0], mesh).get("BodySetup") if mesh else None
                i = self.at(l, body) or next((i for i, e in enumerate(l.package.exports, 1) if l.kind(i) == "BodySetup" and e.outer == mesh), 0)
                if i:
                    out = self.plainer(self.shapes_of(self.values(ref[0], i), lambda: np.concatenate([m.points[t] for m in static_mesh(self.loader, *ref)[-1:] for _, t in m.parts])))
            except PakError as e:
                self.note(f"shape of {ref[1]}: {e}")
            self.solid_no[ref] = self.keep(out)
        return self.solid_no[ref]

    @staticmethod
    def plainer(tris, most=1500):
        """What is hit as exactly as it is seen may be very fine; nobody feels that much"""
        if len(tris) <= most:
            return tris
        points = tris.reshape(-1, 3)
        _, one, i = np.unique(np.round(points, 2), axis=0, return_index=True, return_inverse=True)
        points, t = points[one], i.reshape(-1, 3)
        return points[simpler(points, t, np.zeros(len(t), int), most)[1]]

    def keep(self, tris):
        if not len(tris):
            return -1
        self.solids.append(near_together(np.asarray(tris)))
        return len(self.solids) - 1

    @staticmethod
    def shapes_of(v, whole):
        if str(v.get("CollisionTraceFlag", "")).endswith("UseComplexAsSimple"):
            return whole()
        g, out = v.get("AggGeom"), []
        for b in g.f.get("ConvexElems", []) if g else []:
            out.append(hull([[q.f.get(k, 0) for k in "XYZ"] for q in b.f.get("VertexData", [])]))
        for kind in ("BoxElems", "SphereElems", "SphylElems") if g else ():
            for b in g.f.get(kind, []):
                c, r = b.f.get("Center"), b.f.get("Rotation") or b.f.get("Orientation")
                size = [b.f.get(k, 0) / 2 for k in "XYZ"] if kind[0] == "B" else [b.f.get("Radius", 0)] * 2 + [b.f.get("Radius", 0) + b.f.get("Length", 0) / 2]
                at = BOX * size
                if isinstance(r, Struct) and r.kind == "Rotator":
                    at = at @ _turn_of(r).T
                out.append(hull(at + ([c.f.get(k, 0) for k in "XYZ"] if c else 0)))
        return np.concatenate(out) if out else np.zeros((0, 3, 3))

    def model(self, ref, use, scale=1.0):
        """Number of a place in the scene that shows how this model looks, or -1"""
        key = ref, tuple(use)
        if key not in self.models:
            self.models[key] = -1
            try:
                levels = static_mesh(self.loader, *ref)
                size = float(np.linalg.norm(np.ptp(levels[0].points, 0))) if len(levels[0].points) else 0
                if size:
                    n = len(self.scene.placed)
                    self.scene.stand(ref, levels, np.eye(4), list(use), size * scale, True)
                    self.models[key] = n
            except PakError as e:
                self.note(f"model {ref[1]}: {e}")
        return self.models[key]

    def dress(self):
        """Figures that can become others while the game runs: for each model a Blueprint may put on, which figure that makes of which"""
        rows = []
        for ref in self.clothes:
            row = {}
            for key, n in list(self.figures.items()):
                if n in self.changing and n >= 0:
                    same = self.skeleton(ref) and self.skeleton(ref) == self.skeleton(key[0])
                    if same:                    # other bones would need other movements
                        row[n] = n if key[0] == ref else self.figure(ref, *key[1:], n)
            rows.append(row)
        return P("<H", len(rows)) + b"".join(P("<%dh" % len(self.scene.figures), *(r.get(i, -1) for i in range(len(self.scene.figures)))) for r in rows)

    def figure(self, ref, machine, single, like=-1):
        key = ref, machine, single
        if key not in self.figures:
            self.figures[key] = -1
            moves = self.machine(machine)[0] if machine else [single] if single else []
            moves = moves + self.montage_moves(ref, len(moves))
            try:
                self.scene.add_figure(ref[0], [m[0] for m in moves], self.figure_triangles, whole_moves=True, like=like)
                self.figures[key] = len(self.scene.figures) - 1
            except PakError as e:
                self.note(f"figure {ref[1]}: {e}")
        return self.figures[key]

    def bones(self, ref):
        if ref not in self.made_bones:
            _, s = skeletal_mesh(self.loader, *ref)
            sockets = {}
            for path, l in list(self.loader.packages.items()):
                for i in range(1, len(l.package.exports) + 1):
                    if l.kind(i) == "SkeletalMeshSocket":
                        v = self.values(path, i)
                        sockets[str(v.get("SocketName")).lower()] = str(v.get("BoneName")).lower(), v
            self.made_bones[ref] = [n.lower() for n in s.names], sockets
        return self.made_bones[ref]
    made_bones: dict = {}

    def wave(self, o):
        """Number of a sound in the scene, for a wave or for a cue that plays one"""
        ref = self.home(o)
        if not ref:
            return -1
        if ref not in self.waves:
            self.waves[ref] = -1
            l = self.loader.load(ref[0])
            todo = [ref] if any(l.kind(i) == "SoundWave" for i in range(1, len(l.package.exports) + 1)) else []
            for i in range(1, len(l.package.exports) + 1):
                if l.kind(i) == "SoundNodeWavePlayer":
                    v = self.values(ref[0], i)
                    w = v.get("SoundWave") or v.get("SoundWaveAssetPtr")
                    if isinstance(w, Struct):
                        file = self.loader.find(w.f["AssetPathName"].rsplit(".", 1)[0])
                        todo.append((file, w.f["AssetPathName"].rsplit(".", 1)[-1])) if file else None
                    elif self.home(w):
                        todo.append(self.home(w))
            again = any(l.kind(i) == "SoundNodeLooping" or l.kind(i) in ("SoundWave", "SoundNodeWavePlayer") and self.values(ref[0], i).get("bLooping") for i in range(1, len(l.package.exports) + 1))
            for r in todo[:1]:
                if r != ref and r in self.waves:
                    self.waves[ref] = self.waves[r]
                    continue
                try:
                    self.scene.add_sound(r[0])
                    self.waves[ref] = self.waves[r] = len(self.scene.sounds) - 1
                    self.again.append(again or bool(self.values(r[0], next(i for i, e in enumerate(self.loader.load(r[0]).package.exports, 1) if e.name == r[1])).get("bLooping")))
                except PakError as e:
                    self.note(f"sound {r[1]}: {e}")
        return self.waves[ref]

    def part(self, path, i, c, up, names, bone_of, scale=1.0):
        """One component as the runtime wants it. up: number of the one it hangs on; c: class of the actor"""
        l, v = self.loader.load(path), self.values(path, i)
        kind = l.kind(i)
        cls = self.native(kind)
        if cls not in self.classes:
            raise PakError(f"{kind}: class came too late")
        if kind == "CapsuleComponent" and c.is_a("Character"):              # what the engine gives its figures
            v = {"CapsuleRadius": 34.0, "CapsuleHalfHeight": 88.0, **v}
        elif kind == "SphereComponent" and c.is_a("DefaultPawn"):
            v = {"SphereRadius": 35.0, **v}
        g = lambda k, d: [float(v[k].f.get(n, d)) for n in FIELDS[v[k].kind]] if isinstance(v.get(k), Struct) else [float(d)] * 3
        size = g("RelativeScale3D", 1)
        out = P("<HHhH", self.classes.index(cls), self.name(l.package.exports[i - 1].name.removesuffix("_GEN_VARIABLE")), up, len(names)) + b"".join(P("<H", self.name(n)) for n in names)
        out += P("<9f", *g("RelativeLocation", 0), *g("RelativeRotation", 0), *size)
        on, what, block, notice = self.matters.of(v.get("BodyInstance"), self.usual(kind, c))
        body = v.get("BodyInstance")
        shape, dims = 0, [0.0] * 3
        if kind == "BoxComponent":
            shape, dims = 1, g("BoxExtent", 32)
        elif PARENTS.get(kind) == "SphereComponent" or kind == "SphereComponent":
            shape, dims = 2, [v.get("SphereRadius", 32.0)] * 3
        elif kind == "CapsuleComponent":
            shape, dims = 3, [v.get("CapsuleRadius", 22.0), v.get("CapsuleHalfHeight", 44.0), 0.0]
        elif cls.is_a("StaticMeshComponent") and self.home(v.get("StaticMesh")):
            n = self.solid(self.home(v["StaticMesh"]))
            shape, dims = (4, [float(n), 0.0, 0.0]) if n >= 0 else (0, dims)
        elif kind == "BrushComponent":
            b = self.home(v.get("BrushBodySetup"))
            k = self.at(l, v.get("BrushBodySetup")) if b else 0
            n = self.keep(self.shapes_of(self.values(path, k), lambda: np.zeros((0, 3, 3)))) if k else -1
            shape, dims = (4, [float(n), 0.0, 0.0]) if n >= 0 else (0, dims)
        elif cls.is_a("AIPerceptionComponent") or kind == "PawnSensingComponent":     # how far it sees, where it loses sight, how wide
            eye = next((self.values(path, self.at(l, x)) for x in v.get("SensesConfig") or [] if isinstance(x, Obj) and str(x.cls).endswith("Sight") and self.at(l, x)), {} if kind == "PawnSensingComponent" else None)
            if kind == "PawnSensingComponent":
                dims = [v.get("SightRadius", 5000.0)] * 2 + [v.get("PeripheralVisionAngle", 90.0)]
            elif eye is not None:
                dims = [eye.get("SightRadius", 3000.0), eye.get("LoseSightRadius", 3500.0), eye.get("PeripheralVisionAngleDegrees", 90.0)]
        out += P("<BBBBII", shape, on, what, bool(body and body.f.get("bSimulatePhysics")), block, notice) + P("<3f", *dims)
        model = figure = -1
        if cls.is_a("StaticMeshComponent") and self.home(v.get("StaticMesh")):
            model = self.model(self.home(v["StaticMesh"]), self.refs(l, v.get("OverrideMaterials")), max(map(abs, size)) * scale)
        anim = v.get("AnimClass") or v.get("AnimBlueprintGeneratedClass")
        anim = anim.vars.get("#class") if isinstance(anim, Obj) else None
        bone, socket = -1, None
        if kind == "SkeletalMeshComponent" and self.home(v.get("SkeletalMesh")):
            if str(v.get("AnimationMode", "")).endswith("SingleNode"):
                anim = None
            one = v.get("AnimationData") if anim is None else None
            move = self.home(one.f.get("AnimToPlay")) if isinstance(one, Struct) else None
            single = (*move, one.f.get("bSavedLooping", True), one.f.get("SavedPlayRate", 1.0)) if move else None
            figure = self.figure(self.home(v["SkeletalMesh"]), anim, single)
            if self.dresses(c):
                self.changing.add(figure)
        hang = str(v.get("AttachSocketName", bone_of[1] if bone_of else "None")).lower()
        if bone_of and hang != "none":
            bones, sockets = self.bones(bone_of[0])
            if hang not in bones and hang in sockets:
                socket = sockets[hang][1]
                hang = sockets[hang][0]
            bone = bones.index(hang) if hang in bones else -1
        out += P("<hhhh", model, figure, bone, self.classes.index(anim) if isinstance(anim, Class) and anim in self.classes else -1)
        s = {k: socket.get("Relative" + k) for k in ("Location", "Rotation", "Scale")} if socket else {}
        out += P("<9f", *([s["Location"].f.get(k, 0) for k in "XYZ"] if s.get("Location") else [0] * 3), *([s["Rotation"].f.get(k, 0) for k in ("Pitch", "Yaw", "Roll")] if s.get("Rotation") else [0] * 3), *([s["Scale"].f.get(k, 1) for k in "XYZ"] if s.get("Scale") else [1] * 3))
        more = [(n, self.fit(cls.variables[n], x)) for n, x in v.items() if n in cls.variables and n not in ("RelativeLocation", "RelativeRotation", "RelativeScale3D", "BodyInstance") and (x is not None)]
        return out + self.set(cls, more)

    def set(self, cls, pairs):
        """Variables that are not as the class says"""
        out = P("<H", len(pairs))
        for n, v in pairs:
            t = self.kinds_of(cls)[n]
            b = self.value(v, name=self.named(t))
            if t.kind == "NameProperty" and not isinstance(v, str) or b[0] == OTHER and t.kind != "StructProperty":
                b = P("<B", 0)
            out += P("<H", self.name(n)) + b
        return out

    def kinds_of(self, c):
        if c not in self.lists:
            self.lists[c] = {n: v for x in reversed([x for x in c.chain() if isinstance(x, Class)]) for n, v in x.variables.items()}
        return self.lists[c]

    def tree(self, c):
        """The components of a class: (package, number, parent or -1, variables that name it, where on a figure it hangs)"""
        out, at = [], {}                        # name -> number in the list
        chain = [x for x in c.chain() if isinstance(x, Class) and x.package]

        def put(path, i, name, up, names, socket=None):
            at[name.lower()] = len(out)
            for n in names:
                at[n.lower()] = len(out)
            out.append([path, i, up, names, socket])
        # those that the engine makes: the most special class says last how they are
        natives = {}
        for x in reversed(chain):
            l = x.package
            for i, e in enumerate(l.package.exports, 1):
                if e.outer > 0 and l.package.exports[e.outer - 1].name == "Default__" + x.name and l.kind(i).endswith("Component"):
                    natives[e.name] = l.name, i
        var = {"CollisionCylinder": "CapsuleComponent", "CharacterMesh0": "Mesh", "CharMoveComp": "CharacterMovement"} if c.is_a("Character") else {}
        for n in sorted(natives, key=lambda n: n != "CollisionCylinder"):
            i = natives[n]
            holders = [k for x in chain for k, v in x.defaults.items() if isinstance(v, Obj) and v.name == n and str(v.cls).endswith("Component")]
            put(*i, n, 0 if out and self.loader.load(i[0]).kind(i[1]) != "CharacterMovementComponent" else -1, sorted({*holders, *([var[n]] if n in var else [])} - {"RootComponent"}))
        for x in reversed(chain):
            l = x.package
            scs = next((i for i in range(1, len(l.package.exports) + 1) if l.kind(i) == "SimpleConstructionScript" and l.package.name_of(l.package.exports[i - 1].outer) == x.name), 0)
            if not scs:
                continue

            def node(o, up):
                i = self.at(l, o)
                if not i:
                    return
                v = self.values(l.name, i)
                t = v.get("ComponentTemplate")
                k = self.at(l, t)
                name = str(v.get("InternalVariableName", v.get("VariableName", "")))
                parent = str(v.get("ParentComponentOrVariableName", "None")).lower()
                if parent != "none":
                    up = at.get(parent, up)
                here = up
                if k and l.kind(k).endswith("Component"):
                    here = len(out)
                    put(l.name, k, name, up, [name], v.get("AttachToName"))
                for y in v.get("ChildNodes", []):
                    node(y, here)
            v = self.values(l.name, scs)
            for o in v.get("RootNodes", []):
                node(o, 0 if out else -1)
        return out

    def parts(self, c):
        rows = self.tree(c)
        return P("<H", len(rows)) + b"".join(self.part(path, i, c, up, names, self._hang(rows, up, socket)) for path, i, up, names, socket in rows)

    def _hang(self, rows, up, socket):
        if up < 0 or self.loader.load(rows[up][0]).kind(rows[up][1]) != "SkeletalMeshComponent":
            return None
        ref = self.home(self.values(rows[up][0], rows[up][1]).get("SkeletalMesh"))
        return (ref, socket or "None") if ref else None

    # -------------------------------------------------------------- class
    def curve(self, o, l, field="FloatCurve"):
        """Keys of a curve: how it goes on from there, when, how much, slopes"""
        keys = []
        if o is not None:
            i = self.at(l, o)
            path = l.name
            if not i and self.home(o):
                path, name = self.home(o)
                q = self.loader.load(path)
                i = next((i for i, e in enumerate(q.package.exports, 1) if e.name == name), 0)
            if i:
                v = self.values(path, i)
                curves = [v.get(field)] if field in v else v.get("FloatCurves", [])
                curves = curves if isinstance(curves, list) else [curves]
                keys = [[k.f for k in c.f.get("Keys", [])] if c else [] for c in curves]
        return [P("<H", len(ks)) + b"".join(P("<B4f", {0: 0, 1: 1, 2: 2}.get(k.get("InterpMode", 0) if not isinstance(k.get("InterpMode", 0), str) else {"RCIM_Linear": 0, "RCIM_Constant": 1}.get(k["InterpMode"].rsplit("::", 1)[-1], 2), 0), k.get("Time", 0), k.get("Value", 0), k.get("ArriveTangent", 0), k.get("LeaveTangent", 0)) for k in ks) for ks in (keys or [[]])], max([k.get("Time", 0) for ks in keys for k in ks] or [0])

    def timelines(self, c):
        rows = []
        for x in reversed([x for x in c.chain() if isinstance(x, Class) and x.package]):
            l = x.package
            for i, e in enumerate(l.package.exports, 1):
                if l.kind(i) != "TimelineTemplate" or l.package.name_of(e.outer) != x.name:
                    continue
                v, name = self.values(l.name, i), e.name.removesuffix("_Template")
                var = lambda track: next((n for n in x.variables if n.replace(" ", "_").startswith(f"{name}_{track}_".replace(" ", "_"))), "None")
                tracks, longest = [], 0
                for k, tag in enumerate(("FloatTracks", "VectorTracks", "EventTracks", "LinearColorTracks")):
                    for t in v.get(tag, []):
                        track = str(t.f.get("TrackName"))
                        data, end = self.curve(t.f.get(("CurveFloat", "CurveVector", "CurveKeys", "CurveLinearColor")[k]), l)
                        longest = max(longest, end)
                        tracks.append(P("<BHB", k, self.name(var(track) if k != 2 else f"{name}__{track}__EventFunc"), len(data)) + b"".join(data))
                length = longest if str(v.get("LengthMode", "")).endswith("LastKeyFrame") else v.get("TimelineLength", 5.0)
                rows.append(P("<HfBHHHH", self.name(name), length, bool(v.get("bLoop")) | bool(v.get("bAutoPlay")) << 1, self.name(f"{name}__UpdateFunc"), self.name(f"{name}__FinishedFunc"), self.name(var("_Direction")), len(tracks)) + b"".join(tracks))
        return P("<H", len(rows)) + b"".join(rows)

    def bindings(self, c):
        """What the class listens to: buttons, axes, its own components"""
        buttons, axes, own = [], [], []
        for x in [x for x in c.chain() if isinstance(x, Class) and x.package]:
            l = x.package
            for i, e in enumerate(l.package.exports, 1):
                if l.package.name_of(e.outer) != x.name or not l.kind(i).endswith("Binding"):
                    continue
                v = self.values(l.name, i)
                for b in v.get("InputActionDelegateBindings", []):
                    buttons.append((self.actions.get(b.f["InputActionName"], 0), b.f))
                for b in v.get("InputKeyDelegateBindings", []):
                    key = b.f["InputChord"].f["Key"].f["KeyName"]
                    buttons.append((1 << BUTTONS[PAD[key]] if key in PAD else 0, b.f))
                for b in v.get("InputAxisDelegateBindings", []):
                    axes.append((b.f["InputAxisName"], b.f["FunctionNameToBind"]))
                for b in v.get("InputAxisKeyDelegateBindings", []):
                    axes.append(("#" + b.f["AxisKey"].f["KeyName"], b.f["FunctionNameToBind"]))
                for b in v.get("ComponentDelegateBindings", []):
                    own.append((b.f["ComponentPropertyName"], b.f["DelegatePropertyName"], b.f["FunctionNameToBind"]))
        out = P("<H", len(buttons)) + b"".join(P("<HBBH", mask, self.number(f"EInputEvent::{b.get('InputKeyEvent', 'IE_Pressed')}".replace("EInputEvent::EInputEvent::", "EInputEvent::")), bool(b.get("bExecuteWhenPaused")), self.name(b["FunctionNameToBind"])) for mask, b in buttons)
        out += P("<H", len(axes))
        for name, f in axes:
            keys = {AXES[name[1:]]: 1.0} if name[1:] in AXES else dict(self.axes.get(name, {}))
            for k, by in self.mouse.get(name, {}).items():      # the mouse is the right stick, if nothing else is
                if not any(k in self.axes.get(n, {}) or n[:1] == "#" and AXES.get(n[1:]) == k for n, _ in axes):
                    keys[k] = by
            out += P("<HHB", self.name(f), self.name(name), len(keys)) + b"".join(P("<Bf", *k) for k in keys.items())
        return out + P("<H", len(own)) + b"".join(P("<HHH", *map(self.name, b)) for b in own)

    # -------------------------------------------------------------- movement of figures
    def machine(self, c):
        """(movements as (package, name), the machine for the runtime) of a class of animations"""
        if c not in self.machines:
            self.machines[c] = [], b""
            try:
                self.machines[c] = self._machine(c)
            except (PakError, KeyError, IndexError) as e:
                self.note(f"movements of {c.name}: {type(e).__name__} {e}")
        return self.machines[c]

    def _machine(self, c):
        l = c.package
        gen = next(i for i, e in enumerate(l.package.exports, 1) if e.name == c.name)
        v, cdo = self.values(l.name, gen), c.defaults
        nodes = [n for n in c.variables if n.startswith("AnimGraphNode_")]
        if nodes and nodes[0].startswith("AnimGraphNode_Root") and not nodes[-1].startswith("AnimGraphNode_Root"):
            nodes.reverse()                     # from 4.26 on they lie the other way round in the file
        moves = []

        def move(o):
            r = self.home(o)
            if not r:
                raise PakError("a movement is missing")
            if r not in moves:
                moves.append(r)
            return moves.index(r)

        def exposed(n):
            """function that is called before a node is used, and variables that are copied"""
            h = n.f.get("EvaluateGraphExposedInputs")
            f = str(h.f.get("BoundFunction", "None")) if h else "None"
            rows = []
            for r in h.f.get("CopyRecords", []) if h else []:
                to = r.f.get("DestProperty")
                rows.append((str(r.f.get("SourcePropertyName", "None")), to.name if isinstance(to, Obj) else "None", str(r.f.get("PostCopyOperation", "")).endswith("NegateBool")))
            return P("<HB", self.name(f), len(rows)) + b"".join(P("<HHB", self.name(a), self.name(b), n) for a, b, n in rows)

        def follow(i, deep=0):
            """from a node to what makes the posture"""
            n = nodes[i]
            s = cdo.get(n)
            if not isinstance(s, Struct) or deep > 20:
                return None
            if s.kind in ("AnimNode_StateMachine", "AnimNode_SequencePlayer", "AnimNode_BlendSpacePlayer"):
                return i
            links = [x for x in s.f.values() if isinstance(x, Struct) and x.kind in ("PoseLink", "ComponentSpacePoseLink")] + [y for x in s.f.values() if isinstance(x, list) for y in x if isinstance(y, Struct) and y.kind == "PoseLink"]
            if s.kind not in ("AnimNode_Root", "AnimNode_StateResult"):
                self.note(f"movements of {c.name}: {s.kind} is passed over")
            for x in links:
                k = len(nodes) - 1 - x.f.get("LinkID", -1)
                r = follow(k, deep + 1) if 0 <= k < len(nodes) else None
                if r is not None:
                    return r
            if s.kind == "AnimNode_UseCachedPose":
                for k, m in enumerate(nodes):
                    if isinstance(cdo.get(m), Struct) and cdo[m].kind == "AnimNode_SaveCachedPose" and k != i:
                        return follow(k, deep + 1)
            return None

        def player(i):
            if i is None:
                return P("<BBfHB", 0, 0, 1.0, self.name("None"), 0) + P("<HB", self.name("None"), 0)
            s = cdo[nodes[i]]
            if s.kind == "AnimNode_SequencePlayer":
                rows = [(move(s.f["Sequence"]), 0.0, 1.0)]
                kind, loop = 1, s.f.get("bLoopAnimation", True)
            else:
                r = self.home(s.f["BlendSpace"])
                q = self.loader.load(r[0])
                b = self.values(r[0], next(i for i, e in enumerate(q.package.exports, 1) if e.name == r[1]))
                rows = [(move(x.f["Animation"]), x.f["SampleValue"].f["X"], x.f.get("RateScale", 1.0)) for x in b.get("SampleData", []) if x.f.get("Animation")]
                if any(abs(x.f["SampleValue"].f["Y"]) > .01 for x in b.get("SampleData", [])):
                    self.note(f"movements of {c.name}: {r[1]}: only the first direction counts")
                    rows = [(move(x.f["Animation"]), x.f["SampleValue"].f["X"], 1.0) for x in b["SampleData"] if x.f.get("Animation") and abs(x.f["SampleValue"].f["Y"]) < .01] or rows[:1]
                kind, loop = 2, s.f.get("bLoop", True)
            rows.sort(key=lambda x: x[1])
            return P("<BBfHB", kind, bool(loop), s.f.get("PlayRate", 1.0), self.name(nodes[i]), len(rows)) + b"".join(P("<Bff", *x) for x in rows) + exposed(s)
        root = follow(v.get("RootAnimNodeIndex", len(nodes) - 1))
        if root is None or cdo[nodes[root]].kind != "AnimNode_StateMachine":
            out = P("<BB", 1, 0) + player(root) + P("<B", 0)
        else:
            m = v["BakedStateMachines"][cdo[nodes[root]].f.get("StateMachineIndexInClass", 0)].f
            out = P("<BB", len(m["States"]), m.get("InitialState", 0))
            for s in m["States"]:
                k = s.f.get("PlayerNodeIndices", [])
                out += player(k[0] if k else follow(s.f["StateRootNodeIndex"]) if s.f["StateRootNodeIndex"] >= 0 else None)
                rows = b""
                for t in s.f["Transitions"]:
                    way, node = m["Transitions"][t.f["TransitionIndex"]].f, t.f["CanTakeDelegateIndex"]
                    n = nodes[node] if node >= 0 else "None"
                    rows += P("<BfHB", way["NextState"], way.get("CrossfadeDuration", .2), self.name(n), bool(t.f.get("bAutomaticRemainingTimeRule"))) + (exposed(cdo[n]) if n in cdo else P("<HB", self.name("None"), 0))
                out += P("<B", len(s.f["Transitions"])) + rows
        return [(*m,) for m in moves], out

    def told(self, moves):
        """Length and speed of movements, and what they announce on the way"""
        out = P("<B", len(moves))
        for r in moves:
            l = self.loader.load(r[0])
            v = self.values(r[0], next(i for i, e in enumerate(l.package.exports, 1) if e.name == r[1]))
            rows = []
            for n in v.get("Notifies", []):
                o, sound = n.f.get("Notify"), -1
                name = str(n.f.get("NotifyName", "None"))
                if isinstance(o, Obj):
                    i = self.at(l, o)
                    w = self.values(r[0], i).get("Sound") if i else None
                    sound = self.wave(w) if w else -1
                time = n.f["EndLink"].f.get("LinkValue", 0) if "LinkValue" not in n.f and n.f.get("Duration", 0) == 0 and "EndLink" in n.f else n.f.get("LinkValue", 0)
                time = n.f.get("DisplayTime", n.f.get("LinkValue", time))
                rows.append(P("<fHh", max(0.0, time + n.f.get("TriggerTimeOffset", 0)), self.name("AnimNotify_" + name), sound))
            out += P("<ffB", v.get("SequenceLength", 0.0), v.get("RateScale", 1.0) or 1.0, len(rows)) + b"".join(rows)
        return out

    # -------------------------------------------------------------- all
    def write_all(self):
        """(the pictures, the logic)"""
        self.scene.add_level(self.path, leave={(k, n) for k, q in enumerate(self.per) for _, n, _ in q[2]}, copies=self.copies)
        logic = self.write(more=self.everything)
        for n in self.scene.notes:
            if "figure in the level" not in n:  # they are here
                self.note(n)
        return self.scene.write(), logic

    def everything(self):
        first = len(self.scene.placed)
        ground, *still = self._ground()
        level = b""
        for k, order in enumerate(self.orders):
            self.turn(k)
            for i, name, c, own, v in order:
                level += self._actor(i, name, c, own, v)
        self.turn(0)
        whole = self.parts_of_the_whole(first)
        kinds = b""
        for c in self.classes:
            real = c.package is not None
            actor = c.is_a("Actor")
            kinds += self.parts(c) if real and actor else P("<H", 0)
            kinds += self.timelines(c) if real else P("<H", 0)
            kinds += self.bindings(c) if real else P("<HHH", 0, 0, 0)
            if real and c.is_a("AnimInstance"):
                moves, data = self.machine(c)
                kinds += P("<B", bool(data)) + (data + self.told(moves) if data else b"")
            else:
                kinds += P("<B", 0)
            kinds += (self.widgets(c) if real and c.is_a("UserWidget") else P("<HH", 0, 0)) + (self.templates(c) if real and actor else P("<H", 0))
        for _, o in list(self.assets.values()):
            if str(getattr(o.cls, "name", o.cls)) == "SkeletalMesh" and self.home(o) and self.changing:
                self.clothes.setdefault(self.home(o), len(self.clothes))
        clothes = self.dress()
        single = P("<H", len(self.figures))
        for (ref, anim, one), n in self.figures.items():
            single += P("<h", n) + (P("<BfB", 1, one[3] or 1.0, bool(one[2])) + self.told([one[:2]]) if one and n >= 0 else P("<B", 0))
        single += self.minds() + self.montage_table()
        done, table = 0, b""
        while done < len(self.assets):
            _, o = list(self.assets.values())[done]
            table += P("<Bh", *self._asset(o))
            done += 1
        sparks = self.effect_table()
        solids = P("<H", len(self.solids))
        for t in self.solids:
            q, i = np.unique(np.round(t.reshape(-1, 3), 3), axis=0, return_inverse=True)
            far = outermost(q)
            at = np.empty(len(q), int)
            at[far] = np.arange(len(q))
            q, i, most = q[far], at[i.reshape(-1)], outermost.most
            solids += P("<HHH", len(q), len(t), most) + q.astype("<f4").tobytes() + i.reshape(-1).astype("<u2").tobytes()
        mode = [self.classes.index(self.mode[k]) if k in self.mode else -1 for k in ("mode", "pawn", "controller", "hud")]
        start = self.scene.start
        turn = float(np.degrees(np.arctan2(start[1, 0], start[0, 0])))
        kill = next((self.values(self.path, i).get("KillZ", -1048575.0) for i in range(1, len(self.l.package.exports) + 1) if self.l.kind(i) == "WorldSettings"), -1048575.0)
        head = P("<4s4h4ffI", b"GAME", *mode, *start[:3, 3], turn, kill, first) + bytes((x + [31] * 24)[k] for x in (self.matters.rays, self.matters.kinds) for k in range(24))
        script = self.scripts()[0]
        n = sum(1 + len(own) for order in self.orders for *_, own, _ in order)
        front = head + solids + ground
        return front + still[0] + bytes(-(len(front) + len(still[0])) % 4) + still[1] + P("<H", len(self.assets)) + table + kinds + single + sparks + clothes + P("<HHh", n, sum(map(len, self.orders)), script) + level + self.tune_table() + whole

    def scripts(self):
        """For each level that belongs together: which actor is its own Blueprint, or -1"""
        out, n = [], 0
        for q, order in zip(self.per, self.orders):
            out.append(next((n + k for k, (i, *_) in enumerate(order) if i == q[4]), -1))
            n += len(order)
        return out

    def tune_table(self):
        s = self.scene
        return P("<H", len(s.tunes)) + b"".join(P("<ffHB", here, all_, self.string(name), again) for (here, all_, name), again in zip(s.tunes, self.again))

    def parts_of_the_whole(self, first):
        """What of everything belongs to which level: where its share begins; it ends where that of the next one does"""
        s, out, n = self.scene, P("<H", len(self.per)), 0
        for k, (order, script) in enumerate(zip(self.orders, self.scripts())):
            sun = s.suns[k] if k < len(s.suns) else None
            placed, field = s.begins[k] if k < len(s.begins) else first, s.fields[k] if k < len(s.fields) else len(s.meadows)
            out += P("<HBhHIHHH", self.string(self.titles[k]), self.at_once[k], script, n, placed, field, *self.ground_begins[k])
            out += P("<B7f", bool(sun), *(sun[0] if sun else (0, 0, 0)), *(sun[1] if sun else (0, 0, 0)), self.hour(self.titles[k], sun[2] if sun else 1))
            n += len(order)
        return out + P("<HIHHH", n, first, len(s.meadows), *self.ground_begins[-1])

    @staticmethod
    def hour(name, strong):
        """The time of day that looks like this level: a weak sun is a late one"""
        return 12.0 if strong >= 1 else 21.0 if "night" in name.lower() or strong < .1 else 18.8

    def _asset(self, o):
        """What it is, and its number among its kind"""
        c = o.cls.name if isinstance(o.cls, Class) else str(o.cls)
        try:
            if c in ("SoundWave", "SoundCue"):
                return 1, self.wave(o)
            if c == "StaticMesh" and self.home(o):
                return 2, self.model(self.home(o), ())
            if c == "AnimMontage":
                return 4, self.montage(o)
            if c == "Texture2D":
                return 5, self.scene.sign(self.home(o)) if self.home(o) else -1
            if c == "BehaviorTree":
                return 3, self.behaviour(o)
            if c == "SkeletalMesh":
                return 8, self.clothes.get(self.home(o), -1)
            if c == "ParticleSystem":
                return 6, self.effect(o)
            if c.startswith("Material") and self.home(o) and self.on_walls(self.home(o)):
                return 7, self.scene.sprite(self.home(o), .8)
        except PakError as e:
            self.note(f"{o.name}: {e}")
        return 0, -1

    def dresses(self, c):
        """Whether this class gives its figures other models"""
        if c not in self.dressing:
            says = lambda x: getattr(x, "name", "") == "SetSkeletalMesh" or "SetSkeletalMesh" in map(str, x if isinstance(x, (list, tuple)) else getattr(x, "args", [])) or any(says(q) for q in (x if isinstance(x, (list, tuple)) else getattr(x, "args", [])) if hasattr(q, "args") or isinstance(q, (list, tuple)))
            self.dressing[c] = any(says(o) for x in c.chain() if isinstance(x, Class) for f in x.functions.values() for o in f.ops.values())
        return self.dressing[c]

    def on_walls(self, ref):
        """Whether a material is made to lie on other things"""
        for _ in range(8):
            l = self.loader.load(ref[0])
            v = self.values(ref[0], next(i for i, e in enumerate(l.package.exports, 1) if e.name == ref[1]))
            up = self.home(v.get("Parent"))
            if not up:
                return "Decal" in str(v.get("MaterialDomain", ""))
            ref = up
        return False

    def _actor(self, i, name, c, own, v):
        l = self.l
        root = v.get("RootComponent")
        order = sorted(own, key=lambda k: l.object(k) is not root)     # numbers stay as in self.level: the runtime sorts by the parent's number
        root = next((k for k in own if l.object(k) is root), None)
        names = {}
        for n, o in v.items():
            if isinstance(o, Obj) and n != "RootComponent":
                names.setdefault(o, []).append(n)
        rows = b""
        for k in own:
            w = self.values(self.path, k)
            up = next((j for j, x in enumerate(own) if l.object(x) is w.get("AttachParent")), -1)
            if up < 0 and k != root and root is not None and self.native(l.kind(k)).is_a("SceneComponent"):
                up = own.index(root)
            hang = None
            if up >= 0 and l.kind(own[up]) == "SkeletalMeshComponent":
                ref = self.home(self.values(self.path, own[up]).get("SkeletalMesh"))
                hang = (ref, "None") if ref else None
            rows += self.part(self.path, k, c, up, [n for n in names.get(l.object(k), []) if n in self.kinds_of(c)], hang)
        kinds, usual = self.kinds_of(c), {n: d for n, (_, d) in self.variables(c).items()}
        more = [(n, self.fit(kinds[n], x)) for n, x in v.items() if n in kinds and not (isinstance(x, Obj) and self.level.get(x) is not None and x in names and str(x.cls).endswith("Component")) and x is not None and n != "RootComponent"]
        more = [(n, x) for n, x in more if isinstance(x, (Obj, Struct, list)) or x != usual.get(n)]
        return P("<HHh", self.string(name), self.classes.index(c), own.index(root) if root else -1) + P("<H", len(own)) + rows + self.set(c, more)

    def _ground(self):
        """Everything nobody asks for but that one can stand on or run into: triangles, and landscapes as heights"""
        out, kinds, lands, count, self.ground_begins = [], {}, b"", 0, []
        for k in range(len(self.per)):
            self.turn(k)
            self.ground_begins.append((len(kinds), count))
            more, n = self._ground_of(k, out, kinds)
            lands += more
            count += n
        self.ground_begins.append((len(kinds), count))
        self.turn(0)
        all_ = np.concatenate([np.concatenate([t.reshape(-1, 9).astype("<f4").view("<u4"), np.full((len(t), 1), n, "<u4")], 1) for n, t in out]) if out else np.zeros((0, 10), "<u4")
        if len(all_):                           # what is near together in the level is near together in memory
            mid = all_[:, :9].copy().view("<f4").reshape(-1, 3, 3).mean(1)
            x, y = (np.floor((mid[:, k] - mid[:, k].min()) / 200).astype(np.int64) for k in (0, 1))
            all_ = all_[np.lexsort((mid[:, 2], sum(((x >> i & 1) << 2 * i) | ((y >> i & 1) << 2 * i + 1) for i in range(12))))]
        still = P("<H", len(kinds)) + b"".join(P("<III", *k[:3]) for k in kinds) + P("<I", len(all_))
        tris = all_.tobytes()
        return P("<H", count) + lands, still, tris

    def _ground_of(self, level, out, kinds):
        l, p = self.l, self.l.package
        mine = {i for i, *_ in self.actors}
        lands = b""
        count = 0
        for i, e in enumerate(p.exports, 1):
            kind = l.kind(i)
            if e.outer in mine:
                continue
            if kind == "LandscapeComponent":
                try:
                    grid = self._heights(i)
                    lands += grid
                    count += 1
                except (PakError, KeyError) as x:
                    self.note(f"ground {e.name}: {x}")
            if not ("StaticMeshComponent" in kind or kind == "BrushComponent"):
                continue
            v = self.values(self.path, i)
            owner = l.object(e.outer).cls if e.outer > 0 else ""
            on, what, block, notice = self.matters.of(v.get("BodyInstance"), "InvisibleWall" if owner == "BlockingVolume" else "NoCollision" if kind == "BrushComponent" else "BlockAll" if "Foliage" not in kind else "NoCollision")
            if not on & 1 or not block:
                continue
            if kind == "BrushComponent":
                k = self.at(l, v.get("BrushBodySetup"))
                tris = self.shapes_of(self.values(self.path, k), lambda: np.zeros((0, 3, 3))) if k else []
            else:
                ref = self.home(v.get("StaticMesh"))
                n = self.solid(ref) if ref else -1
                tris = self.solids[n] if n >= 0 else []
            if not len(tris):
                continue
            m = self.things.matrix(self.path, i)
            body = l.body(i)
            l.tagged(body)
            places = _copies(body, l.end) if "Instanced" in kind and l.end else [np.eye(4)]
            no = kinds.setdefault((what, block, notice, level), len(kinds))
            wide = float(np.linalg.norm(np.ptp(tris.reshape(-1, 3), 0)))
            for k, q in enumerate(places, 1):
                w = m @ q
                if self.copies < len(places) and k * self.copies // len(places) == (k - 1) * self.copies // len(places) or "Instanced" in kind and wide * np.linalg.norm(w[:3, 0]) < 60:
                    continue                    # is not shown, or so small that one steps over it
                t = tris.reshape(-1, 3) @ w[:3, :3].T + w[:3, 3]
                t = t.reshape(-1, 3, 3)
                if np.abs(t).max() > 1048576:   # outside of every world of the engine
                    self.note(f"ground {e.name}: too far away or too big")
                    break
                out.append((no, t[:, ::-1] if np.linalg.det(w[:3, :3]) < 0 else t))
        return lands, count

    def _heights(self, i):
        from assets import _ground
        self.pictures = getattr(self, "pictures", {})
        m = _ground(self.things, self.loader, self.path, i, self.pictures)
        n = int(round(len(m.points) ** .5))
        z = np.round(m.points[:, 2] * 128)
        return P("<H", n) + self.things.matrix(self.path, i)[:3].astype("<f4").tobytes() + np.clip(z, -32768, 32767).astype("<i2").tobytes()


def main():
    import argparse
    from choose import one, source
    from logic import LogicError, read
    a = argparse.ArgumentParser(description="A level of a game with its own Blueprints, for the Dreamcast. Needs your own, unencrypted game.")
    a.add_argument("game", help="a .pak or a folder")
    a.add_argument("level", help="name of the level")
    a.add_argument("out", help="makes OUT.prs (what is to be seen) and OUT.prg (what happens)")
    a.add_argument("--logic", metavar="FILE.prl", help="what the game does in C++, written again (vm/logic.py GAME --template FILE.prl makes the file to fill in)")
    a = a.parse_args()
    try:
        loader = Loader(source(a.game))
        if a.logic:
            loader.supply(read(a.logic).load())
        g = Game(loader, one(loader, a.level, ("World",)))
        for end, data in zip((".prs", ".prg"), g.write_all()):
            with open(a.out + end, "wb") as f:
                f.write(data)
            print(f"{a.out}{end}: {len(data) // 1024} KB")
        if g.scene.music:                       # long sounds, played from the disc
            os.makedirs(a.out + ".music", exist_ok=True)
            for name, data in g.scene.music.items():
                with open(os.path.join(a.out + ".music", name + ".PRM"), "wb") as f:
                    f.write(data)
            print(f"{a.out}.music: {len(g.scene.music)} long sounds, {sum(map(len, g.scene.music.values())) // 1024} KB")
    except (PakError, LogicError, OSError) as e:
        sys.exit(str(e))
    own = g.own_code()
    if own:
        print(f"   {len(own)} functions of the game's own C++ are called and are not there: {', '.join(own[:8])}{' ...' * (len(own) > 8)}. See --logic")
    for n in g.notes:
        print("  ", n)


if __name__ == "__main__":
    main()

"""Build named Swan shaders as embedded SPIR-V for a C application."""
import ast
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

Path = pathlib.Path
# Ignore C strings, character literals and comments while balancing parentheses.
TOKEN = re.compile(r"""//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|\bSW_SHADER(?:_FILE|_PARTICLES)?\b|[()]""")
# The generated static assertions check this order against swan.h.
ROLES = """PRIMARY PRIMARY_CONTENT SECONDARY SECONDARY_CONTENT ACCENT ACCENT_CONTENT
NEUTRAL NEUTRAL_CONTENT BASE_100 BASE_200 BASE_300 BASE_CONTENT INFO INFO_CONTENT
SUCCESS SUCCESS_CONTENT WARNING WARNING_CONTENT ERROR ERROR_CONTENT MUTED""".split()


def field(role):
    first, *rest = role.lower().split("_")
    return first + "".join(word.title() for word in rest)


# App data follows the 16 bytes of Inputs in the 128 bytes of push constants
# that every Vulkan driver has. A larger struct goes in a buffer, filled by
# vkCmdUpdateBuffer, which takes up to 64 KB. Keep both in step with the runtime.
PUSH_LIMIT = 112
DATA_LIMIT = 65536
DATA_TYPES = {"float": "float", "int": "int", "int32_t": "int",
              "unsigned": "uint", "unsigned int": "uint", "uint32_t": "uint"}
DATA_MAIN = re.compile(r"\bfloat4\s+main\s*\(\s*SwanFragment\s+\w+\s*,\s*(\w+)\s+\w+\s*\)")
FRAGMENT = re.compile(r"\bSwanFragment\s+(\w+)")
COMMENT = re.compile(r"//[^\n]*|/\*[\s\S]*?\*/")


DEFINE = re.compile(r"^[ \t]*#[ \t]*define[ \t]+(\w+)[ \t]+(-?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?[fFuU]?)[ \t]*$", re.M)


def constants(path):
    """The app's #defines that are plain numbers. Shaders in the file have them too."""
    found = {}
    for name, value in DEFINE.findall(COMMENT.sub(" ", path.read_text())):
        found.setdefault(name, set()).add(value)
    # One with several values depends on an #if, which isn't read here.
    return {name: values.pop() for name, values in found.items() if len(values) == 1}


def data_struct(path, name, numbers):
    """The C struct as Slang, and its size. Every field is 4 bytes, so both
    languages lay it out the same way, without padding."""
    source = COMMENT.sub(" ", path.read_text())
    found = re.search(rf"\bstruct\s+{name}\s*\{{([^{{}}]*)\}}", source)
    if not found:
        sys.exit(f"{path}: main takes a {name}, so define struct {name} in this file, "
                 "without nested structs")
    fields, size = "", 0
    for line in found[1].split(";")[:-1]:
        line = " ".join(line.split())
        for size_name in re.findall(r"\[ ?([A-Za-z_]\w*) ?\]", line):
            if not numbers.get(size_name, "").isdigit():
                sys.exit(f"{path}: struct {name}: {size_name} isn't a whole number that this file "
                         f"defines. Shader data needs one, as in #define {size_name} 8")
        line = re.sub(r"\[ ?([A-Za-z_]\w*) ?\]", lambda m: f"[{numbers[m[1]]}]", line)
        field = re.fullmatch(r"(unsigned int|\w+) (\w+(?: ?\[ ?\d+ ?\])?(?: ?, ?\w+(?: ?\[ ?\d+ ?\])?)*)", line)
        if not field or field[1] not in DATA_TYPES:
            sys.exit(f"{path}: struct {name}: '{line}' can't be shader data. Use float, int or "
                     "uint32_t, or arrays of them with a number as the size")
        fields += f"    {DATA_TYPES[field[1]]} {field[2]};\n"
        for item in field[2].split(","):
            count = re.search(r"\d+(?= ?\])", item)
            size += 4 * (int(count[0]) if count else 1)
    if not 0 < size <= DATA_LIMIT:
        sys.exit(f"{path}: struct {name} is {size} bytes. Shader data can be 4 to {DATA_LIMIT}")
    return f"struct {name} {{\n{fields}}};\n", size


DATA_BUFFER = "[[vk::binding(4,0)]] StructuredBuffer<%s> swanData;\n"

INPUTS = """
struct Inputs { uint width, height; float time; uint present; %s };
[[vk::push_constant]] ConstantBuffer<Inputs> inputs;
"""

PRELUDE = """
[[vk::binding(0,0)]] RWStructuredBuffer<uint> pixels;
[[vk::image_format("rgba8")]]
[[vk::binding(1,0)]] RWTexture2D<float4> swanOutput;
float3 swanRGB(uint c) {
    return float3((c >> 16) & 255, (c >> 8) & 255, c & 255) / 255.0;
}
uint swanPack(float4 rgba) {
    uint4 c = uint4(round(255.0 * saturate(rgba)));
    return (c.a << 24) | (c.r << 16) | (c.g << 8) | c.b;
}
struct SwanTheme {
    float3 """ + ", ".join(map(field, ROLES)) + """;
    float3 glow(float intensity) {
        float x = saturate(intensity) * 255.0;
        uint i = uint(x);
        return lerp(swanRGB(pixels[i]), swanRGB(pixels[min(i+1, 255u)]), frac(x));
    }
    float3 bands(float t) {
        float x = frac(t) * 256.0;
        uint i = uint(x);
        return lerp(swanRGB(pixels[256 + (i & 255u)]), swanRGB(pixels[256 + ((i+1) & 255u)]), frac(x));
    }
};
struct SwanFragment {
    float2 uv, size, at;
    float light, tint;
    float3 primary, accent;
    float time;
    SwanTheme theme;
};
SwanTheme swanTheme() {
    SwanTheme theme;
""" + "".join(f"    theme.{field(role)} = swanRGB(pixels[512 + {i}]);\n"
              for i, role in enumerate(ROLES)) + """
    return theme;
}
""" + Path(__file__).with_name("colors.slang").read_text()

KERNEL = """
#line 1 "swan-kernel"
[shader("compute")]
[numthreads(8,8,1)]
void swanRamp(uint3 id : SV_DispatchThreadID) {
    uint i = id.y * 16 + id.x;
    pixels[i] = swanPack(float4(swanGlowStop(swanTheme(), i / 255.0), 1));
    pixels[256 + i] = swanPack(float4(swanBandStop(swanTheme(), i / 256.0), 1));
}

// A shader's transparency shows the colour behind the drawing.
float4 swanOver(float4 color) {
    return float4(lerp(swanRGB(inputs.present), color.rgb, color.a), 1);
}

float4 swanShade(uint2 id) {
    uint2 size = uint2(inputs.width, inputs.height);
    SwanFragment f;
    f.time = inputs.time;
    f.size = float2(size);
    f.uv = (float2(id.xy) + 0.5) / f.size;
    f.at = (float2(id.xy) + 0.5 - 0.5 * f.size) * 2.0 / f.size.y;
    f.light = f.tint = 0;
    SWAN_LIGHT
    f.theme = swanTheme();
    f.primary = f.theme.primary;
    f.accent = f.theme.accent;
    return saturate(main(f SWAN_DATA));
}

[shader("compute")]
[numthreads(8,8,1)]
void swanImage(uint3 id : SV_DispatchThreadID) {
    if (id.x >= inputs.width || id.y >= inputs.height) return;
    swanOutput[id.xy] = swanOver(swanShade(id.xy));
}

[shader("compute")]
[numthreads(8,8,1)]
void swanKernel(uint3 id : SV_DispatchThreadID) {
    if (id.x >= inputs.width || id.y >= inputs.height) return;
    float4 color = swanShade(id.xy);
    if (inputs.present != 0) color = swanOver(color);
    pixels[512 + """ + str(len(ROLES)) + """ + id.y * inputs.width + id.x] = swanPack(color);
}
"""


# Particles stay in a buffer between frames. Each step moves every one, then
# each adds its light to the pixels it covers, as fixed point because Vulkan
# 1.1 only has integer atomics. main sees the total at its pixel.
PARTICLE_PRELUDE = """
struct SwanStep { uint index, count, step; float aspect; };
struct SwanSpot { float2 at; float radius, light, tint; };
[[vk::binding(3,0)]] RWStructuredBuffer<uint> swanLight;
float random(uint a, uint b) {
    uint h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u;
    h = (h ^ (h >> 15)) * 0x2C1B3C6Du;
    h = (h ^ (h >> 12)) * 0x297A2D39u;
    return float((h ^ (h >> 15)) >> 8) / 16777216.0;
}
"""

PARTICLE_KERNEL = """
[[vk::binding(2,0)]] RWStructuredBuffer<Particle> swanParticles;
SwanStep swanStepInfo(uint i) {
    SwanStep s;
    s.index = i;
    s.count = SWAN_COUNT;
    s.step = inputs.present;
    s.aspect = float(inputs.width) / float(inputs.height);
    return s;
}
[shader("compute")]
[numthreads(64,1,1)]
void swanStart(uint3 id : SV_DispatchThreadID) {
    if (id.x < SWAN_COUNT) swanParticles[id.x] = start(swanStepInfo(id.x));
}
[shader("compute")]
[numthreads(64,1,1)]
void swanStep(uint3 id : SV_DispatchThreadID) {
    if (id.x >= SWAN_COUNT) return;
    Particle p = swanParticles[id.x];
    step(p, swanStepInfo(id.x) SWAN_STEP_DATA);
    swanParticles[id.x] = p;
}
[shader("compute")]
[numthreads(64,1,1)]
void swanSplat(uint3 id : SV_DispatchThreadID) {
    if (id.x >= SWAN_COUNT) return;
    SwanSpot s = spot(swanParticles[id.x]);
    float2 size = float2(inputs.width, inputs.height);
    float2 c = 0.5 * (s.at * size.y + size);
    float r = clamp(0.5 * s.radius * size.y, 1.0, 64.0);
    // Also false for NaN, which would otherwise cover the whole drawing.
    if (!(all(c > -r) && all(c < size + r))) return;
    int2 lo = max(int2(floor(c - r)), 0);
    int2 hi = min(int2(ceil(c + r)), int2(size) - 1);
    for (int y = lo.y; y <= hi.y; y++) {
        for (int x = lo.x; x <= hi.x; x++) {
            float2 d = (float2(x, y) + 0.5 - c) / r;
            float fall = saturate(1.0 - dot(d, d));
            uint light = uint(clamp(s.light, 0.0, 64.0) * fall * fall * 1024.0 + 0.5);
            if (light == 0) continue;
            uint at = 2 * (uint(y) * inputs.width + uint(x));
            InterlockedAdd(swanLight[at], light);
            InterlockedAdd(swanLight[at + 1], uint(float(light) * saturate(s.tint)));
        }
    }
}
"""
PARTICLE_LIGHT = """uint swanAt = 2 * (id.y * inputs.width + id.x);
    uint swanSum = swanLight[swanAt];
    f.light = float(swanSum) / 1024.0;
    f.tint = swanSum == 0 ? 0.0 : float(swanLight[swanAt + 1]) / float(swanSum);"""
STEP_DATA = re.compile(r"\bvoid\s+step\s*\(\s*inout\s+Particle\s+\w+\s*,\s*SwanStep\s+\w+\s*(?:,\s*(\w+)\s+\w+\s*)?\)")


def particle_stride(reflection):
    for parameter in json.loads(reflection.read_text())["parameters"]:
        if parameter["name"] == "swanParticles":
            return parameter["type"]["resultType"]["sizes"][0]["value"]


def blocks(path):
    source = path.read_text()
    tokens = iter(TOKEN.finditer(source))
    for token in tokens:
        if not token[0].startswith("SW_SHADER"):
            continue
        start = re.compile(r"\s*\(\s*([A-Za-z_]\w*)\s*,").match(source, token.end())
        if not start:
            continue
        depth = 0
        for end in tokens:
            depth += (end[0] == "(") - (end[0] == ")")
            if depth == 0:
                break
        else:
            sys.exit(f"{path}: missing ')' after {token[0]}")
        body = source[start.end():end.start()]
        count = 0
        if token[0].endswith("_PARTICLES"):
            number = re.match(r"\s*(\d+)\s*,", body)
            if not number or not 0 < int(number[1]) <= 1 << 22:
                sys.exit(f"{path}: {token[0]}({start[1]}, ...) needs a number of particles, "
                         "up to 4194304, after the name")
            count = int(number[1])
            body = " " * number.end() + body[number.end():] if "\n" not in number[0] else \
                "\n" * number[0].count("\n") + body[number.end():]
        if token[0].endswith("_FILE"):
            filename = ast.literal_eval(body.strip())
            if not isinstance(filename, str):
                sys.exit(f"{path}: SW_SHADER_FILE expects a quoted path")
            file = path.parent / filename
            yield start[1], file, 1, file.read_text(), 0
        else:
            line = 1 + source.count("\n", 0, start.end())
            indent = start.end() - source.rfind("\n", 0, start.end()) - 1
            yield start[1], path, line, " " * indent + body, count


def digest(data):
    return hashlib.sha256(data).hexdigest()


OCTAL = [f"\\{byte:03o}" for byte in range(256)]


def kept_file(compiler, cache, text, entries, include):
    # Moving a shader within its file changes only the lines in messages.
    source = re.sub(r"^#line \d+", "#line", text, flags=re.M)
    version = Path(compiler).resolve().stat()
    key = digest(repr((source, entries, str(include.resolve()), compiler,
                       version.st_mtime_ns, version.st_size)).encode())
    return cache / f"{key}.json"


def kept_shader(compiler, cache, text, line, entries, include):
    """What compile_shader gave for the same shader before, or None."""
    kept = kept_file(compiler, cache, text, entries, include)
    try:
        found = json.loads(kept.read_text())
        if (found["line"] == line or not found["messages"]) and all(
                digest(Path(file).read_bytes()) == sha for file, sha in found["imports"].items()):
            os.utime(kept)  # so it isn't the next to be cleared out
            return 0, found["messages"], bytes.fromhex(found["spirv"]), found["stride"]
    except (OSError, ValueError, KeyError):
        pass
    return None


def compile_shader(compiler, cache, temp, text, line, entries, include):
    """slangc's exit code and messages, the SPIR-V, and a particle's size."""
    temp.mkdir()
    src, binary, reflection, imports = (temp / f"shader.{end}" for end in
                                        ("slang", "spv", "json", "d"))
    src.write_text(text)
    result = subprocess.run([compiler, str(src), "-I", str(include),
                             *(word for entry in entries for word in ("-entry", entry)),
                             "-fvk-use-entrypoint-name", "-reflection-json", str(reflection),
                             "-depfile", str(imports), "-target", "spirv",
                             "-profile", "spirv_1_3", "-o", str(binary)],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, errors="replace")
    if result.returncode:
        return result.returncode, result.stdout, b"", 0
    spirv, stride = binary.read_bytes(), particle_stride(reflection) or 0
    # "shader.spv: file file", with a backslash before spaces in names.
    names = re.findall(r"(?:\\.|[^\s\\])+", imports.read_text().split(": ", 1)[1])
    files = [Path(re.sub(r"\\(.)", r"\1", name)) for name in names]
    kept = kept_file(compiler, cache, text, entries, include)
    new = temp / "kept"
    new.write_text(json.dumps({
        "line": line, "messages": result.stdout, "spirv": spirv.hex(), "stride": stride,
        "imports": {str(file): digest(file.read_bytes()) for file in files
                    if file.resolve() != src.resolve()}}))
    shutil.copy(new, f"{kept}.{os.getpid()}")
    os.replace(f"{kept}.{os.getpid()}", kept)
    return 0, result.stdout, spirv, stride


def generate(out, sources, folder, cache):
    seen = {}
    for source in sources:
        numbers = constants(Path(source))
        for name, path, line, body, count in blocks(Path(source)):
            if name in seen:
                sys.exit(f"{path}: duplicate shader {name}")
            if not seen:
                out.write('#include "shader-runtime.h"\n')
                for index, role in enumerate(ROLES + ["COLOR_COUNT"]):
                    out.write(f'_Static_assert(SW_{role} == {index}, "shader theme layout");\n')
            plain = COMMENT.sub(" ", body)
            main = DATA_MAIN.search(plain)
            step = STEP_DATA.search(plain) if count else None
            if count and not step:
                sys.exit(f"{path}: {name} needs void step(inout Particle p, SwanStep s), "
                         "with the app's struct after it if it takes one")
            types = {m[1] for m in (main, step) if m and m[1]}
            if len(types) > 1:
                sys.exit(f"{path}: {name}: step and main take different structs")
            data = types.pop() if types else None
            struct_text, size = data_struct(Path(source), data, numbers) if data else ("", 0)
            pushed = size <= PUSH_LIMIT
            # Only for the app's code, and only those it uses.
            used = set(re.findall(r"\b[A-Za-z_]\w*", plain))
            own = set(re.findall(r"#\s*define\s+(\w+)", plain))
            shared = [n for n in numbers if n in used and n not in own]
            defines = "".join(f"#define {n} {numbers[n]}\n" for n in shared)
            undefines = "".join(f"\n#undef {n}" for n in shared)
            argument = ", inputs.data" if pushed else ", swanData[0]"
            kernel = KERNEL.replace("SWAN_LIGHT", PARTICLE_LIGHT if count else "")
            if count:
                kernel = '\n#line 1 "swan-particles"' + PARTICLE_KERNEL.replace(
                    "SWAN_COUNT", f"{count}u").replace(
                    " SWAN_STEP_DATA", argument if step[1] else "") + kernel
            text = (struct_text + INPUTS % (f"{data} data;" if data and pushed else "") +
                    ("" if pushed else DATA_BUFFER % data) + PRELUDE +
                    (PARTICLE_PRELUDE if count else "") +
                    defines + f'#line {line} {json.dumps(str(path))}\n' + body + undefines +
                    kernel.replace(" SWAN_DATA", argument if main else ""))
            entries = ["swanKernel", "swanImage", "swanRamp"]
            if count:
                entries += ["swanStart", "swanStep", "swanSplat"]
            # A shader that uses the clock moves by itself.
            moves = any(re.search(rf"\b{f}\s*\.\s*time\b", plain)
                        for f in set(FRAGMENT.findall(plain)))
            seen[name] = size, count, moves, (text, line, entries, path.parent)
    if not seen:
        return
    compiler = shutil.which("slangc")
    if not compiler:
        sys.exit("swan: shader builds need slangc (Arch: shader-slang)")
    results = {name: kept_shader(compiler, cache, *job) for name, (*_, job) in seen.items()}
    changed = [name for name, result in results.items() if not result]
    if changed:
        from concurrent.futures import ThreadPoolExecutor  # slow to import
        # Each slangc takes a core and a few hundred megabytes.
        with ThreadPoolExecutor(min(4, os.cpu_count() or 1)) as pool:
            compiled = pool.map(lambda name: compile_shader(
                compiler, cache, folder / name, *seen[name][-1]), changed)
            results.update(zip(changed, compiled))
    out.write('#pragma GCC diagnostic ignored "-Woverlength-strings"\n')
    for name, (size, count, moves, _) in seen.items():
        code, messages, spirv, stride = results[name]
        sys.stderr.write(messages)
        if code:
            sys.exit(code)
        # As a string, which compiles much faster than a list of numbers.
        out.write(f"static const _Alignas(uint32_t) char swan_code_{name}[] =\n")
        for at in range(0, len(spirv), 1024):
            out.write('"' + "".join(map(OCTAL.__getitem__, spirv[at:at + 1024])) + '"\n')
        out.write(f";\nSW__DEFINE_SHADER({name}, {size}, {count}, {stride}, {int(moves)})\n")


def main(output, sources):
    cache = Path(output).resolve().parent / "spirv"
    cache.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as temp, open(output, "w") as out:
        generate(out, sources, Path(temp), cache)
    # Every edit leaves a file here, so keep only those used lately.
    for old in sorted(cache.glob("*.json"), key=lambda f: f.stat().st_mtime)[:-100]:
        old.unlink(missing_ok=True)


try:
    main(sys.argv[1], sys.argv[2:])
except (OSError, SyntaxError, ValueError) as error:
    sys.exit(f"swan: {error}")

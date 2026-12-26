use crate::{imports, profile, skin};
use anyhow::{ensure, Context, Result};
use sha2::{Digest, Sha256};
use std::{
    env,
    fmt::Write,
    fs,
    path::{Path, PathBuf},
    process::Command,
};

fn execute(cmd: &mut Command) -> Result<()> {
    let status = cmd
        .status()
        .with_context(|| format!("Starting {:?}", cmd.get_program()))?;
    ensure!(status.success(), "{cmd:?} returned {status}");
    Ok(())
}
struct Toolchain {
    compiler: PathBuf,
    sdk: PathBuf,
    version: String,
}
impl Toolchain {
    fn discover() -> Result<Self> {
        let programs =
            PathBuf::from(env::var_os("ProgramFiles(x86)").context("Windows build host required")?);
        let result = Command::new(programs.join("Microsoft Visual Studio/Installer/vswhere.exe"))
            .args([
                "-latest",
                "-products",
                "*",
                "-requires",
                "Microsoft.VisualStudio.Component.VC.v141.x86.x64",
                "-property",
                "installationPath",
                "-utf8",
            ])
            .output()?;
        let vs = String::from_utf8(result.stdout)?;
        ensure!(
            result.status.success() && !vs.trim().is_empty(),
            "Install Visual Studio v141 x86 and XP tools"
        );
        let compiler = Path::new(vs.trim()).join("VC/Tools/MSVC/14.16.27023");
        ensure!(
            compiler.join("bin/Hostx64/x86/cl.exe").is_file(),
            "Missing v141 compiler"
        );
        let sdk = programs.join("Windows Kits/10");
        let version = fs::read_dir(sdk.join("Lib"))?
            .filter_map(Result::ok)
            .filter(|e| {
                e.path().join("um/x86/kernel32.lib").is_file()
                    && sdk
                        .join("bin")
                        .join(e.file_name())
                        .join("x64/rc.exe")
                        .is_file()
            })
            .map(|e| e.file_name().to_string_lossy().into_owned())
            .max()
            .context("Windows SDK missing")?;
        ensure!(
            sdk.join("Lib/10.0.10240.0/ucrt/x86/libucrt.lib").is_file(),
            "XP static CRT missing"
        );
        Ok(Self {
            compiler,
            sdk,
            version,
        })
    }
    fn command(&self, tool: &str, out: &Path) -> Result<Command> {
        let (vc, sdk, v) = (&self.compiler, &self.sdk, &self.version);
        let bin = vc.join("bin/Hostx64/x86");
        let rc = sdk.join(format!("bin/{v}/x64"));
        let path = env::var_os("PATH").unwrap_or_default();
        let mut cmd = Command::new(match tool {
            "cl.exe" => bin.join(tool),
            "rc.exe" => rc.join(tool),
            _ => PathBuf::from(tool),
        });
        cmd.current_dir(out)
            .env("VSLANG", "1033")
            .env(
                "PATH",
                env::join_paths(
                    [bin, vc.join("bin/Hostx64/x64"), rc]
                        .into_iter()
                        .chain(env::split_paths(&path)),
                )?,
            )
            .env(
                "INCLUDE",
                env::join_paths([
                    vc.join("include"),
                    sdk.join("Include/10.0.10240.0/ucrt"),
                    sdk.join(format!("Include/{v}/shared")),
                    sdk.join(format!("Include/{v}/um")),
                ])?,
            )
            .env(
                "LIB",
                env::join_paths([
                    vc.join("lib/x86"),
                    sdk.join("Lib/10.0.10240.0/ucrt/x86"),
                    sdk.join(format!("Lib/{v}/um/x86")),
                ])?,
            );
        Ok(cmd)
    }
}
fn digest(path: &Path) -> Result<String> {
    Ok(format!("{:x}", Sha256::digest(fs::read(path)?)))
}
fn cmake_path(path: &Path) -> String {
    path.to_string_lossy().replace('\\', "/")
}
fn https(tc: &Toolchain, repo: &Path, out: &Path) -> Result<()> {
    let src = repo.join("Source/Https");
    let deps = repo.join(".build/dependencies");
    fs::create_dir_all(&deps)?;
    let archive = deps.join("mbedtls-3.6.8.tar.bz2");
    let hash = "bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b";
    if !archive.is_file() || digest(&archive)? != hash {
        execute(Command::new("curl.exe").args(["--fail","--location","--proto","=https","--proto-redir","=https","--output"]).arg(&archive).arg("https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2"))?;
    }
    ensure!(digest(&archive)? == hash, "TLS dependency checksum failed");
    if !deps.join("mbedtls-3.6.8/CMakeLists.txt").is_file() {
        execute(
            Command::new("tar.exe")
                .arg("-xf")
                .arg(&archive)
                .arg("-C")
                .arg(&deps),
        )?;
    }
    let pem = src.join("cacert.pem");
    ensure!(
        digest(&pem)? == "a41b5d356aea97a529fe27e0f7316d2f9d946d75927476cf9cf1b90637d00505",
        "Invalid CA bundle"
    );
    let mut header = String::from("#pragma once\nstatic const unsigned char HttpsRoots[]={");
    for row in fs::read(pem)?.chunks(256) {
        for byte in row {
            write!(header, "{byte},")?;
        }
        header.push_str("\r\n");
    }
    header.push_str("0};\r\n");
    fs::write(out.join("https_roots.generated.h"), header)?;
    let compiler = cmake_path(&tc.compiler.join("bin/Hostx64/x86/cl.exe"));
    let build = out.join("https-build");
    execute(
        tc.command("cmake", out)?
            .arg("-S")
            .arg(src.as_path())
            .arg("-B")
            .arg(&build)
            .args([
                "-G",
                "Ninja",
                "-DCMAKE_BUILD_TYPE=Release",
                "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
            ])
            .arg(format!("-DCMAKE_C_COMPILER={compiler}"))
            .arg(format!("-DCMAKE_CXX_COMPILER={compiler}"))
            .arg(format!("-DDEPENDENCIES={}", cmake_path(&deps)))
            .arg(format!("-DGENERATED={}", cmake_path(out))),
    )?;
    execute(
        tc.command("cmake", out)?
            .arg("--build")
            .arg(&build)
            .args(["--parallel", "4"]),
    )?;
    let licenses = out.join("Addons/Licenses");
    fs::create_dir_all(&licenses)?;
    let tls = deps.join("mbedtls-3.6.8/LICENSE");
    let ca = src.join("MPL-2.0.txt");
    fs::copy(&tls, licenses.join("MbedTLS-LICENSE.txt"))?;
    fs::copy(&ca, licenses.join("MozillaCA-LICENSE.txt"))?;
    let notices = out.join("notices.generated.txt");
    fs::write(&notices,format!("Dungeon Runners Addons third-party notices\r\n\r\nMbed TLS 3.6.8, used under Apache-2.0.\r\nSource: https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-3.6.8\r\n\r\n{}\r\nMozilla CA certificate bundle, used under MPL-2.0.\r\nSource: https://github.com/MaxmilianBaron/Dungeon-Runners-Addons/tree/main/Source/Https\r\n\r\n{}",fs::read_to_string(tls)?,fs::read_to_string(ca)?))?;
    fs::write(
        out.join("notices.generated.rc"),
        format!("301 RCDATA \"{}\"", cmake_path(&notices)),
    )?;
    execute(
        tc.command("rc.exe", out)?
            .args(["/nologo", "/fonotices.res", "notices.generated.rc"]),
    )
}

const REPO: &str = env!("CARGO_MANIFEST_DIR");
pub fn build_https(out: &Path) -> Result<()> {
    fs::create_dir_all(out)?;
    https(
        &Toolchain::discover()?,
        Path::new(REPO),
        &std::path::absolute(out)?,
    )
}
pub fn build(game: &Path, out: &Path) -> Result<()> {
    let repo = Path::new(REPO);
    let src = repo.join("Source");
    let game = &std::path::absolute(game)?;
    let out = &std::path::absolute(out)?;
    for name in ["game.pki", "game.pkg"] {
        ensure!(game.join(name).is_file(), "Missing {name}");
    }
    fs::create_dir_all(out)?;
    let normalized = |p: &Path| -> Result<PathBuf> {
        Ok(PathBuf::from(
            p.canonicalize()?.to_string_lossy().to_lowercase(),
        ))
    };
    ensure!(
        !normalized(out)?.starts_with(normalized(game)?),
        "Select output outside the game"
    );
    let tc = Toolchain::discover()?;
    fs::write(
        out.join("client_compatibility.generated.h"),
        profile::generate(&fs::read(src.join("client_compatibility.json"))?)?,
    )?;
    skin::build(game, out)?;
    crate::catalog::generate(game, out)?;
    crate::definitions::export(game, out)?;
    https(&tc, repo, out)?;
    compile(&tc, &src, out)?;
    let contract = fs::read(repo.join("Build/windows-xp-imports.json"))?;
    for lib in ["d3d9.dll", "Addons.dll"] {
        imports::validate(&fs::read(out.join(lib))?, &contract)?;
    }
    for name in [
        "DamageMeter",
        "HideGoldLabels",
        "CooldownTimers",
        "Nameplates",
        "BetterCharacterSheet",
        "MythicDropSounds",
        "MythicCollection",
        "WishingWellTracker",
        "CursorCircle",
        "SortBankPages",
        "Moveeverything",
        "Loadouts",
        "Leaderboard",
        "Controller",
        "EnhancedSettings",
        "TradeAuction",
        "SallySamFinder",
    ] {
        let dir = Path::new("Addons").join(name);
        fs::create_dir_all(out.join(&dir))?;
        let ini = dir.join("addon.ini");
        fs::copy(repo.join(&ini), out.join(&ini))?;
    }
    let licenses = out.join("Addons/Licenses");
    fs::copy(repo.join("LICENSE"), licenses.join("LICENSE.txt"))?;
    for name in ["AardvarkUI", "AardvarkHook", "AardvarkAudio"] {
        fs::copy(
            src.join(name).join("LICENSE"),
            licenses.join(format!("{name}-LICENSE.txt")),
        )?;
    }
    Ok(())
}
fn compile(tc: &Toolchain, src: &Path, out: &Path) -> Result<()> {
    let rules = out.join("rules.obj");
    execute(
        Command::new("rustc")
            .args([
                "--edition=2021",
                "--crate-type=lib",
                "--target=i686-pc-windows-gnullvm",
                "--emit=obj",
                "-Cpanic=abort",
                "-Copt-level=3",
                "-Ccodegen-units=1",
            ])
            .arg(src.join("rules.rs"))
            .arg("-o")
            .arg(&rules),
    )?;
    execute(
        tc.command("cl.exe", out)?
            .args([
                "/nologo",
                "/O2",
                "/MT",
                "/EHsc",
                "/std:c++17",
                "/utf-8",
                "/Fe:RulesCheck.exe",
            ])
            .arg(format!("/I{}", out.display()))
            .arg(src.join("../Build/RulesCheck.cpp"))
            .arg(&rules),
    )?;
    execute(&mut Command::new(out.join("RulesCheck.exe")))?;
    for (dll, def, files) in [
        ("d3d9", "d3d9", &["addon_loader.cpp"][..]),
        (
            "Addons",
            "damage_meter",
            &[
                "native_addon.cpp",
                "native_hooks.cpp",
                "mouse_look_hooks.cpp",
                "overlay.cpp",
                "AardvarkUI/ui.cpp",
                "AardvarkAudio/src/audio.cpp",
                "AardvarkAudio/src/wave.cpp",
                "AardvarkAudio/src/mp3.cpp",
            ][..],
        ),
    ] {
        let mut cmd = tc.command("cl.exe", out)?;
        cmd.args([
            "/nologo",
            "/O2",
            "/MT",
            "/EHsc",
            "/std:c++17",
            "/Zc:threadSafeInit-",
            "/utf-8",
            "/W4",
            "/DUNICODE",
            "/D_UNICODE",
            "/DWIN32_LEAN_AND_MEAN",
            "/DNOMINMAX",
            "/DWINVER=0x0501",
            "/D_WIN32_WINNT=0x0501",
            "/D_USING_V110_SDK71_",
        ])
        .arg(format!("/I{}", out.display()))
        .arg(format!("/I{}", src.join("AardvarkAudio/include").display()))
        .arg("/LD")
        .args(files.iter().map(|name| src.join(name)))
        .args([
            "/link",
            "/SUBSYSTEM:WINDOWS,5.01",
            "/OSVERSION:5.1",
            "/DYNAMICBASE",
            "/NXCOMPAT",
        ])
        .arg(format!("/OUT:{dll}.dll"))
        .arg(format!("/DEF:{}", src.join(format!("{def}.def")).display()));
        if dll == "Addons" {
            cmd.arg(&rules).arg(out.join("https-build/AddonHttps.lib"));
            for lib in ["mbedtls", "mbedx509", "mbedcrypto"] {
                cmd.arg(out.join(format!("https-build/mbedtls/library/{lib}.lib")));
            }
            cmd.args("notices.res user32.lib gdi32.lib advapi32.lib winhttp.lib ws2_32.lib dinput8.lib dxguid.lib".split_whitespace());
        }
        execute(&mut cmd)?;
    }
    Ok(())
}

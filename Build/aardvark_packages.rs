use std::{env, path::PathBuf, process::ExitCode};

fn main() -> ExitCode {
    let args: Vec<PathBuf> = env::args_os().skip(1).map(PathBuf::from).collect();
    if matches!(args.as_slice(), [flag] if flag == std::path::Path::new("--help") || flag == std::path::Path::new("-h"))
    {
        println!("aardvark-packages MANIFEST [--assets DIR] [--zip FILE] [--embedded MANIFEST] [--allow PATH]...");
        return ExitCode::SUCCESS;
    }
    match addon_tools::verify::run(&args) {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => {
            eprintln!("Package verification failed: {error:#}");
            ExitCode::FAILURE
        }
    }
}

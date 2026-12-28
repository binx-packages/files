//! The same work as speed.bx, with what Rust programs use for it.

use std::sync::atomic::{AtomicUsize, Ordering};
use std::time::{Duration, Instant};
use std::{env, fs};

fn ms(what: &str, mut work: impl FnMut() -> usize) {
    let (mut best, mut count) = (Duration::MAX, 0);
    for _ in 0..3 {
        let start = Instant::now();
        count = work();
        best = best.min(start.elapsed());
    }
    println!("{what}|Rust|{}|{count}", best.as_nanos() as f64 / 1e6);
}

fn walker(top: &str) -> ignore::WalkBuilder {
    let mut b = ignore::WalkBuilder::new(top);
    b.hidden(false).ignore(false).git_global(false).filter_entry(|e| e.file_name() != ".git");
    b
}

fn main() {
    let args: Vec<String> = env::args().collect();
    let (top, small, to) = (&args[1], &args[2], &args[3]);
    ms("walk (ms)", || walkdir::WalkDir::new(top).min_depth(1).into_iter().map(Result::unwrap).count());
    ms("walk, in order of name (ms)", || {
        walkdir::WalkDir::new(top).min_depth(1).sort_by_file_name().into_iter().map(Result::unwrap).count()
    });
    ms("walk with .gitignore (ms)", || walker(top).build().map(Result::unwrap).count() - 1);
    ms("walk with .gitignore, 8 cores (ms)", || {
        let count = AtomicUsize::new(0);
        walker(top).threads(8).build_parallel().run(|| {
            Box::new(|e| {
                e.unwrap();
                count.fetch_add(1, Ordering::Relaxed);
                ignore::WalkState::Continue
            })
        });
        count.into_inner() - 1
    });
    ms("glob **/*.bx (ms)", || glob::glob(&format!("{top}/**/*.bx")).unwrap().map(Result::unwrap).count());
    ms("size of a folder (ms)", || fs_extra::dir::get_size(top).unwrap() as usize);

    let mut n = 0;
    let options = fs_extra::dir::CopyOptions::new().copy_inside(true);
    ms("copy a folder (ms)", || {
        n += 1;
        fs_extra::dir::copy(small, format!("{to}/rust-{n}"), &options).unwrap();
        0
    });
    let start = Instant::now();
    for i in 1..=n {
        fs::remove_dir_all(format!("{to}/rust-{i}")).unwrap();
    }
    println!("remove a folder (ms)|Rust|{}|0", start.elapsed().as_nanos() as f64 / 1e6 / n as f64);
}

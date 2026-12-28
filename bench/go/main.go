// The same work as speed.bx, with what Go programs use for it.
package main

import (
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"time"

	"github.com/bmatcuk/doublestar/v4"
	"github.com/otiai10/copy"
)

func ms(what, who string, work func() int) {
	best, count := time.Hour, 0
	for range 3 {
		start := time.Now()
		count = work()
		best = min(best, time.Since(start))
	}
	fmt.Printf("%s|%s|%f|%d\n", what, who, float64(best.Nanoseconds())/1e6, count)
}

func must[T any](v T, err error) T {
	if err != nil {
		panic(err)
	}
	return v
}

func walk(top string, each func(path string, d fs.DirEntry) error) int {
	count := 0
	err := filepath.WalkDir(top, func(path string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if path == top {
			return nil
		}
		if err := each(path, d); err != nil {
			return err
		}
		count++
		return nil
	})
	if err != nil {
		panic(err)
	}
	return count
}

func main() {
	top, small, to := os.Args[1], os.Args[2], os.Args[3]
	ms("walk, in order of name (ms)", "Go", func() int {
		return walk(top, func(string, fs.DirEntry) error { return nil })
	})
	ms("glob **/*.bx (ms)", "Go", func() int {
		return len(must(doublestar.FilepathGlob(top + "/**/*.bx")))
	})
	ms("size of a folder (ms)", "Go", func() int {
		size := 0
		walk(top, func(_ string, d fs.DirEntry) error {
			if d.Type().IsRegular() {
				size += int(must(d.Info()).Size())
			}
			return nil
		})
		return size
	})

	n := 0
	ms("copy a folder (ms)", "Go", func() int {
		n++
		if err := copy.Copy(small, fmt.Sprintf("%s/go-%d", to, n), copy.Options{PreserveTimes: true}); err != nil {
			panic(err)
		}
		return 0
	})
	start := time.Now()
	for i := range n {
		if err := os.RemoveAll(fmt.Sprintf("%s/go-%d", to, i+1)); err != nil {
			panic(err)
		}
	}
	fmt.Printf("remove a folder (ms)|Go|%f|0\n", float64(time.Since(start).Nanoseconds())/1e6/float64(n))
}

# VeinExplorer and Windows File Explorer

Both programs did the same work on the same computer, with the same files. Each time is the average of three runs.

| Test | VeinExplorer | File Explorer | Difference |
|---|---:|---:|---:|
| Copy a folder of 20,011 files (153 MB) | **5.1 s** | 28.3 s | 5.6x faster |
| Send that folder to the Recycle Bin | **0.11 s** | 13.7 s | 123x faster |
| Delete that folder for good | **1.1 s** | 5.7 s | 5.1x faster |
| Find a file by its name in all of `C:` | **1.2 s** | 57.9 s | 47x faster |
| Open a folder of 1,000,000 files | **0.42 s** | 3.3 s | 7.7x faster |
| Copy 2,050 small files to a shared folder | **4.8 s** | 22.5 s | 4.7x faster |
| Extract a ZIP of 10,019 files | **16.8 s** | 49.8 s | 3.0x faster |
| Move 20,000 loose files within a drive | **19.9 s** | 37.0 s | 1.9x faster |
| Copy one file of 1 GB to a shared folder | **2.7 s** | 3.3 s | about the same |

The recordings further down show the run closest to the average. Long ones are sped up by the same amount on both sides, and say so. The side lists are blurred because they show the folders and drives of the computer.

## How it was measured

- **Computer:** Windows 11 (build 26100), AMD Ryzen 5 9600X, 64 GB of memory. The files were on an NVMe SSD and the shared folder on a SATA SSD.
- **Programs:** VeinExplorer 0.5.0-alpha.3, a release build, and the File Explorer that comes with Windows. The antivirus of Windows was on.
- **Turns:** both programs worked one after the other, never at the same time. Who goes first changed in each round.
- **Keys:** a script pressed the same keys a person would: select all, copy, paste, delete. In File Explorer, **Extract All** and the search were started through its own commands.
- **Start and end:** time starts with the last key or click. Copies, moves and extractions end when every file is there with its full size, and deletions when the folder is gone. The search ends when the file shows, and the big folder when the count at the bottom stops changing.
- **Files:** text made up for the test, with sizes that vary.

## What to keep in mind

- The shared folder is on the same computer. It goes through the file sharing of Windows, but not through a cable or Wi-Fi, where the network can be the limit for both.
- Something read before may still be in memory. Each program went first in some of the rounds, so neither always had that advantage.
- The computer was in normal use, with other programs open.
- Searching depends on where the file is. Here it was four folders deep, and each search began with the program just opened. VeinExplorer goes on looking after it shows the first match.
- File Explorer shows the first rows of the big folder in less than a second, and goes on counting. VeinExplorer uses more memory for it: 172 MB, against about 120 MB.
- The Recycle Bin takes VeinExplorer so little because it sends the folder whole. File Explorer goes through every file in it first.
- It is one computer. Yours will give other numbers.

## Every run

| Test | VeinExplorer | File Explorer |
|---|---|---|
| Copy a folder of 20,011 files (153 MB) | 4.7 s, 5.0 s, 5.6 s | 27.5 s, 27.3 s, 30.1 s |
| Send that folder to the Recycle Bin | 0.11 s, 0.11 s, 0.11 s | 13.4 s, 13.1 s, 14.5 s |
| Delete that folder for good | 1.0 s, 1.0 s, 1.3 s | 4.9 s, 5.0 s, 7.3 s |
| Find a file by its name in all of `C:` | 0.98 s, 1.1 s, 1.6 s | 61.9 s, 60.0 s, 51.9 s |
| Open a folder of 1,000,000 files | 0.42 s, 0.41 s, 0.45 s | 3.3 s, 3.2 s, 3.3 s |
| Copy 2,050 small files to a shared folder | 5.3 s, 4.2 s, 4.9 s | 22.1 s, 19.4 s, 25.8 s |
| Extract a ZIP of 10,019 files | 18.3 s, 14.2 s, 18.0 s | 49.4 s, 44.8 s, 55.3 s |
| Move 20,000 loose files within a drive | 14.8 s, 23.1 s, 21.7 s | 39.9 s, 35.4 s, 35.6 s |
| Copy one file of 1 GB to a shared folder | 3.1 s, 2.3 s, 2.6 s | 3.1 s, 3.9 s, 2.8 s |

## Recordings

### Copy a folder of 20,011 files (153 MB)

![Copy a folder of 20,011 files (153 MB), in both programs](benchmark/copy.gif)

### Send that folder to the Recycle Bin

![Send that folder to the Recycle Bin, in both programs](benchmark/recycle.gif)

### Delete that folder for good

![Delete that folder for good, in both programs](benchmark/delete.gif)

### Find a file by its name in all of `C:`

![Find a file by its name in all of `C:`, in both programs](benchmark/find.gif)

### Open a folder of 1,000,000 files

![Open a folder of 1,000,000 files, in both programs](benchmark/million.gif)

### Copy 2,050 small files to a shared folder

![Copy 2,050 small files to a shared folder, in both programs](benchmark/share.gif)

### Extract a ZIP of 10,019 files

![Extract a ZIP of 10,019 files, in both programs](benchmark/extract.gif)

### Move 20,000 loose files within a drive

![Move 20,000 loose files within a drive, in both programs](benchmark/move.gif)

### Copy one file of 1 GB to a shared folder

![Copy one file of 1 GB to a shared folder, in both programs](benchmark/log.gif)

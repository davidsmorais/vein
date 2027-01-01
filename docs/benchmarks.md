# VeinExplorer and Windows File Explorer

The two programs did the same tests on the same computer, with the same files. Each time is the average of three tests.

| Test | VeinExplorer | File Explorer | Difference |
|---|---:|---:|---:|
| Copy a folder of 20,011 files (153 MB) | **5.1 s** | 28.3 s | 5.6x faster |
| Move that folder to the Recycle Bin | **0.11 s** | 13.7 s | 123x faster |
| Delete that folder permanently | **1.1 s** | 5.7 s | 5.1x faster |
| Find a file by its name on the full `C:` drive | **1.2 s** | 57.9 s | 47x faster |
| Open a folder of 1,000,000 files | **0.42 s** | 3.3 s | 7.7x faster |
| Copy 2,050 small files to a shared folder | **4.8 s** | 22.5 s | 4.7x faster |
| Extract a ZIP of 10,019 files | **16.8 s** | 49.8 s | 3.0x faster |
| Move 20,000 files on the same drive | **19.9 s** | 37.0 s | 1.9x faster |
| Copy one file of 1 GB to a shared folder | **2.7 s** | 3.3 s | almost the same |

The recordings at the end of this document show the test that is nearest to the average. The long recordings have a higher speed. This speed is the same for the two programs, and the recording shows it. The side lists are blurred because they show the folders and the drives of the computer.

## Test method

- **Computer:** Windows 11 (build 26100), AMD Ryzen 5 9600X, 64 GB of memory. The files were on an NVMe SSD. The shared folder was on a SATA SSD.
- **Programs:** a release build of VeinExplorer 0.5.0-alpha.3, and the File Explorer of Windows. The Windows antivirus was on.
- **Sequence:** the two programs did not work at the same time. The program that started first changed in each round.
- **Keys:** a script pressed the keys that a person uses: select all, copy, paste and delete. In File Explorer, the script started **Extract All** and the search with the commands of File Explorer.
- **Start:** the time starts with the last key or click.
- **End of copies, moves and extractions:** the time stops when all the files exist with their full size.
- **End of deletions:** the time stops when the folder does not exist.
- **End of the search:** the time stops when the window shows the file.
- **End of the folder with 1,000,000 files:** the time stops when the number at the bottom of the window does not change.
- **Files:** text files that a script made for the test. Their sizes are different.

## Limits of the test

- The shared folder is on the same computer. The data goes through the Windows file sharing, but not through a cable or Wi-Fi. In a real network, the network can limit the two programs.
- The memory of the computer can contain data from a previous test. Each program started first in some of the rounds. Thus, no program always had this advantage.
- The computer was in normal use, with other programs open.
- The search time changes with the location of the file. In this test, the file was four folders below the drive. Each search started immediately after the program opened. VeinExplorer continues the search after it shows the first result.
- File Explorer shows the first rows of the large folder in less than one second, and then it continues to count. VeinExplorer uses more memory for this folder: 172 MB. File Explorer uses approximately 120 MB.
- VeinExplorer moves the full folder to the Recycle Bin in one step. File Explorer first reads all the files in the folder. This is the cause of the large difference.
- These are the results of only one computer. Your computer will give different numbers.

## All the results

| Test | VeinExplorer | File Explorer |
|---|---|---|
| Copy a folder of 20,011 files (153 MB) | 4.7 s, 5.0 s, 5.6 s | 27.5 s, 27.3 s, 30.1 s |
| Move that folder to the Recycle Bin | 0.11 s, 0.11 s, 0.11 s | 13.4 s, 13.1 s, 14.5 s |
| Delete that folder permanently | 1.0 s, 1.0 s, 1.3 s | 4.9 s, 5.0 s, 7.3 s |
| Find a file by its name on the full `C:` drive | 0.98 s, 1.1 s, 1.6 s | 61.9 s, 60.0 s, 51.9 s |
| Open a folder of 1,000,000 files | 0.42 s, 0.41 s, 0.45 s | 3.3 s, 3.2 s, 3.3 s |
| Copy 2,050 small files to a shared folder | 5.3 s, 4.2 s, 4.9 s | 22.1 s, 19.4 s, 25.8 s |
| Extract a ZIP of 10,019 files | 18.3 s, 14.2 s, 18.0 s | 49.4 s, 44.8 s, 55.3 s |
| Move 20,000 files on the same drive | 14.8 s, 23.1 s, 21.7 s | 39.9 s, 35.4 s, 35.6 s |
| Copy one file of 1 GB to a shared folder | 3.1 s, 2.3 s, 2.6 s | 3.1 s, 3.9 s, 2.8 s |

## Recordings

### Copy a folder of 20,011 files (153 MB)

![Copy a folder of 20,011 files (153 MB), in the two programs](benchmark/copy.gif)

### Move that folder to the Recycle Bin

![Move that folder to the Recycle Bin, in the two programs](benchmark/recycle.gif)

### Delete that folder permanently

![Delete that folder permanently, in the two programs](benchmark/delete.gif)

### Find a file by its name on the full `C:` drive

![Find a file by its name on the full `C:` drive, in the two programs](benchmark/find.gif)

### Open a folder of 1,000,000 files

![Open a folder of 1,000,000 files, in the two programs](benchmark/million.gif)

### Copy 2,050 small files to a shared folder

![Copy 2,050 small files to a shared folder, in the two programs](benchmark/share.gif)

### Extract a ZIP of 10,019 files

![Extract a ZIP of 10,019 files, in the two programs](benchmark/extract.gif)

### Move 20,000 files on the same drive

![Move 20,000 files on the same drive, in the two programs](benchmark/move.gif)

### Copy one file of 1 GB to a shared folder

![Copy one file of 1 GB to a shared folder, in the two programs](benchmark/log.gif)

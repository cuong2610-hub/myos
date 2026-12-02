Giai đoạn I – Hoàn thiện nền tảng hệ điều hành
Đang phát triển
v2.9.2 – ELF32 Loader & Userland
•	ELF32 executable loader.
•	Chạy chương trình độc lập ở Ring 3.
•	Quản lý process và thread.
•	Syscall hoàn chỉnh hơn.
•	User stack và memory isolation.
•	Process exit và thu hồi tài nguyên.
•	Chạy chương trình từ /bin.
Mục tiêu: MyOS có thể chạy chương trình riêng mà không cần nhúng code vào kernel.
v2.9.3 – Process & System Services
•	Scheduler cải tiến.
•	Blocking I/O.
•	IPC (Inter-Process Communication).
•	Signals hoặc cơ chế thông báo tương đương.
•	Process synchronization.
•	System service architecture.
•	Quản lý tài nguyên process.
Mục tiêu: Các ứng dụng có thể hoạt động độc lập và giao tiếp với nhau.
v3.0 – Storage & 64-bit Architecture
Đây là một milestone kiến trúc rất quan trọng.
•	FAT16 trước, sau đó FAT32.
•	Đọc và ghi ổ đĩa.
•	ATA PIO, sau đó AHCI.
•	Partition table MBR và GPT.
•	Virtual filesystem hoàn thiện hơn.
•	Chuyển dần sang x86_64.
•	UEFI boot.
•	Long mode.
•	Mở rộng địa chỉ bộ nhớ.

Đã triển khai (v2.9.4):
•	ATA PIO (LBA28) đọc/ghi sector trên primary/secondary master+slave.
•	MBR primary partition parser.
•	FAT16 đọc/ghi: tạo/ghi đè/xóa file, mkdir, duyệt thư mục con, mount tại /disk.
•	VFS có API ghi: write_file, unlink, mkdir.
•	Ảnh đĩa MBR+FAT16 16 MiB sinh lúc build (tools/mkfat16.cpp).

Đã triển khai (v2.9.5):
•	FAT32 đọc/ghi, tự nhận FAT16/FAT32 theo BPB và số cluster.
•	Root directory FAT32 dạng chuỗi cluster, FAT entry 32-bit, free-space quét theo bước 4 byte.
•	Ảnh đĩa mặc định 64 MiB MBR+FAT32 (tools/mkfat.cpp); giữ mode FAT16 cho ảnh cũ.

Đã triển khai (v2.9.6 - Storage Hardening):
•	ATA PIO dùng khóa theo channel và yield thay vì tắt interrupt suốt quá trình truyền.
•	Kiểm tra BPB, sức chứa bảng FAT theo số cluster và biên partition trước khi mount.
•	Fault injection cho cấp phát FAT: test rollback không để lại cluster mồ côi.
•	CI chạy bộ test QEMU trên cả ảnh FAT16 16 MiB và FAT32 mặc định.
•	PMM ghi nhớ các range E820 reserved và không giải phóng chúng; dọn file thừa.

Đã triển khai (v3.0.0 - Block Devices, GPT & AHCI):
•	Block device layer 64-bit LBA, kiểm tra biên và chia nhỏ request; ATA đăng ký ata0..ata3.
•	Partition layer tự chọn GPT (protective MBR 0xEE) hoặc MBR; GPT kiểm tra CRC32 header và entry array.
•	AHCI driver: PCI probe, ABAR MMIO, IDENTIFY, READ/WRITE DMA EXT 48-bit, FLUSH CACHE EXT; đăng ký ahci0..ahci3.
•	FAT mount quét mọi block device và partition MBR/GPT; boot/disk hiển thị tên thiết bị và loại bảng.
•	Tool mkfat thêm mode gpt; test QEMU cho GPT và AHCI.

Còn lại của v3.0:
•	x86_64 long mode, UEFI boot, mở rộng địa chỉ bộ nhớ.
Tại sao phải chuyển 64-bit?
MyOS hiện tại là hệ điều hành 32-bit. Nếu muốn hướng tới máy tính hiện đại, hỗ trợ bộ nhớ lớn và phần cứng mới, x86_64 nên được triển khai sớm, trước khi hệ sinh thái ứng dụng phát triển quá nhiều.
Tôi khuyên giữ bản 32-bit ổn định trong một nhánh riêng để không mất thành quả hiện tại.
Giai đoạn II – Hỗ trợ phần cứng
v3.1 – Hardware & Driver Framework
•	PCI/PCIe enumeration.
•	ACPI.
•	APIC và interrupt routing.
•	Timer chính xác.
•	Driver framework.
•	USB 2.0.
•	USB 3.x/xHCI.
•	USB keyboard và mouse.
•	USB Mass Storage.
•	Driver màn hình cơ bản.
Mục tiêu: MyOS có thể hoạt động trên phần cứng thật, không chỉ QEMU.
v3.2 – Graphics & Display System
•	Framebuffer.
•	Vẽ pixel, hình học, bitmap.
•	Font rendering.
•	Hỗ trợ độ phân giải màn hình.
•	Double buffering.
•	Image rendering.
•	Mouse cursor.
•	Hardware-independent graphics API.
Mục tiêu: Có thể vẽ giao diện đồ họa hoàn chỉnh.
v3.3 – Desktop Environment
•	Desktop và wallpaper.
•	Taskbar.
•	Start menu.
•	Window Manager.
•	Cửa sổ có thể di chuyển và thay đổi kích thước.
•	Mouse interaction.
•	Keyboard shortcuts.
•	Notifications.
•	Desktop icons.
•	Login screen.
Mục tiêu: MyOS có giao diện desktop thực sự.
Giai đoạn III – Hệ sinh thái ứng dụng
v3.4 – Core Applications
File Manager
Terminal
Text Editor
Settings
Task Manager
Image Viewer
Các ứng dụng cần xây dựng:
•	File Manager.
•	Terminal Emulator.
•	Text Editor.
•	Settings.
•	Task Manager.
•	System Monitor.
•	Calculator.
•	Image Viewer.
•	Archive Manager.
•	Application Launcher.
v3.5 – Application & Package Management
•	Định dạng executable riêng hoặc ELF64.
•	Package Manager.
•	Cài đặt và gỡ ứng dụng.
•	Dependency management.
•	Application SDK.
•	API dành cho lập trình viên.
•	Bộ thư viện chuẩn.
•	Documentation.
•	Repository ứng dụng.
Mục tiêu: Người khác có thể viết và phân phối phần mềm cho MyOS.
Giai đoạn IV – Internet và multimedia
v4.0 – Networking
•	Ethernet driver.
•	ARP.
•	IPv4.
•	ICMP.
•	UDP.
•	TCP.
•	DHCP.
•	DNS.
•	Socket API.
•	TLS.
•	HTTPS.
Ứng dụng mục tiêu:
•	Ping.
•	Network Manager.
•	Web Browser cơ bản.
•	Download Manager.
v4.1 – Audio System
•	Audio driver.
•	Sound output.
•	Audio input.
•	Mixer.
•	Volume control.
•	Audio API.
•	Music player.
v4.2 – Multimedia
•	Video playback.
•	Image formats.
•	Audio codecs.
•	Video codecs.
•	Media Player.
•	Screenshot.
•	Screen recording.
v4.3 – Advanced Desktop
•	Dark Mode và Light Mode.
•	Multiple desktops.
•	Window snapping.
•	Drag and drop.
•	Clipboard.
•	Search.
•	Notifications.
•	Themes.
•	Customization.
Giai đoạn V – Bảo mật và độ ổn định
Đây là phần không nên bỏ qua nếu MyOS muốn trở thành hệ điều hành dùng hằng ngày.
v5.0 – Security Architecture
•	User accounts.
•	User permissions.
•	File permissions.
•	Kernel/user isolation.
•	NX và W^X.
•	ASLR.
•	Syscall validation.
•	Process sandboxing.
•	Secure boot support.
•	Disk encryption.
•	Authentication.
v5.1 – Reliability
•	Kernel panic handler.
•	Crash logging.
•	Recovery environment.
•	Filesystem consistency checks.
•	Memory leak detection.
•	Driver failure isolation.
•	Automated regression testing.
•	Stress testing.
•	Power management.
v5.2 – System Management
•	Installer.
•	Uninstaller.
•	System updater.
•	Recovery tools.
•	Backup and restore.
•	System configuration.
•	Boot manager.
•	Shutdown và restart an toàn.
Mục tiêu: Người dùng có thể cài đặt, cập nhật, khôi phục và sử dụng MyOS mà không cần can thiệp vào source code.
Giai đoạn VI – Mở rộng như một hệ điều hành thương mại
v6.0 – Advanced Hardware
•	SMP và multicore.
•	Advanced power management.
•	ACPI hoàn chỉnh hơn.
•	GPU acceleration.
•	Advanced storage drivers.
•	Bluetooth.
•	Wi-Fi.
•	Printer.
•	Webcam.
•	Microphone.
•	Multiple monitors.
v7.0 – Software Compatibility
•	POSIX compatibility layer.
•	libc hoàn thiện.
•	ELF64.
•	Toolchain riêng.
•	GCC/Clang porting.
•	SDL support.
•	Application compatibility layer.
•	Port các phần mềm mã nguồn mở.
Nếu muốn chạy trực tiếp ứng dụng Windows thì còn cần một lớp tương thích API rất lớn; không chỉ cần ELF Loader.
v8.0 – Performance & Optimization
•	Scheduler tối ưu.
•	Memory management tối ưu.
•	I/O caching.
•	Filesystem caching.
•	Multithreaded applications.
•	GPU acceleration.
•	Boot optimization.
•	Power efficiency.
•	Profiling tools.
v9.0 – Ecosystem
•	Kho ứng dụng trực tuyến.
•	Developer SDK hoàn chỉnh.
•	Tài liệu lập trình.
•	Plugin system.
•	Application store.
•	Theme store.
•	Automated updates.
•	Community contributions.
v10.0 – MyOS General-Purpose OS
Mục tiêu phát hành:
•	Cài đặt độc lập trên máy tính.
•	Khởi động bằng UEFI.
•	Hỗ trợ phần cứng phổ biến trong phạm vi đã công bố.
•	Desktop hoàn chỉnh.
•	Quản lý file và ứng dụng.
•	Internet.
•	Audio và video.
•	Bảo mật.
•	Cập nhật hệ thống.
•	Developer SDK.
•	Hệ sinh thái phần mềm.
•	Kiểm thử độ ổn định dài hạn.


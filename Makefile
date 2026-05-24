XDG_SHELL_XML_FILE=/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml

client: client.c gen-xdg-shell
	cc -o client client.c utils.c wl_seat.c xdg-shell-protocol.c -lwayland-client -lxkbcommon -lrt
	./client

server: server.c
	cc -o server server.c -lwayland-server
	./server

gen-xdg-shell: $(XDG_SHELL_XML_FILE)
	wayland-scanner private-code < $(XDG_SHELL_XML_FILE) > xdg-shell-protocol.c
	wayland-scanner client-header < $(XDG_SHELL_XML_FILE) > xdg-shell-client-protocol.h

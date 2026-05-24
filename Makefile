client: client.c
	cc -o client client.c xdg-shell-protocol.c -lwayland-client -lrt
	./client

server: server.c
	cc -o server server.c -lwayland-server
	./server

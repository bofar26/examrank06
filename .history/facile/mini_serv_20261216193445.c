// 做一个 多客户端聊天服务器：客户端互相发消息，服务器负责转发
// 关键约束是 非阻塞，用 select 实现 I/O 多路复用。
// read fds, write fds, all fds

#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <netinet/ip.h>
#include <sys/select.h>

int		count = 0; //客户端计数器
int		max_fd = 0; //当前最大的fd值
int		ids[65536]; // fd → 客户端id（第几个连进来的）
char	*msgs[65536]; // fd → 该客户端未处理完的消息缓冲区

fd_set	rfds, wfds, afds;
char	buf_read[1001], buf_write[42];
// buf_read 每次recv的临时缓冲区，1000个字节+\0
// buf_write 发通知用的小缓冲区

// ------------START COPY-PASTE FROM GIVEN MAIN------------------

// 从缓冲区里提取一条完整消息（以 \n 结尾算一条）
int extract_message(char **buf, char **msg)
{
	char	*newbuf;
	int	i;

	*msg = 0;
	if (*buf == 0)
		return (0);
	i = 0;
	while ((*buf)[i])
	{
		if ((*buf)[i] == '\n')
		{
			newbuf = calloc(1, sizeof(*newbuf) * (strlen(*buf + i + 1) + 1));
			if (newbuf == 0)
				return (-1);
			strcpy(newbuf, *buf + i + 1);
			*msg = *buf;
			(*msg)[i + 1] = 0;
			*buf = newbuf;
			return (1);
		}
		i++;
	}
	return (0);
}

// 把 add 拼接到 buf 末尾，释放旧的 buf，返回新字符串。
char *str_join(char *buf, char *add)
{
	char	*newbuf;
	int		len;

	if (buf == 0)
		len = 0;
	else
		len = strlen(buf);
	newbuf = malloc(sizeof(*newbuf) * (len + strlen(add) + 1));
	if (newbuf == 0)
		return (0);
	newbuf[0] = 0;
	if (buf != 0)
		strcat(newbuf, buf);
	free(buf);
	strcat(newbuf, add);
	return (newbuf);
}

// ----------------------END COPY-PASTE-----------------------

// 系统调用失败时统一调用，往 stderr 打印并退出
void	fatal_error()
{
	write(2, "Fatal error\n", 12);
	exit(1);
}

// 遍历所有 fd，向除了 author 之外、且 select 认为当前可写的 fd 发送消息
	//注意⚠️是str不是msg
void	notify_other(int othor, char *str)
{
	for (int fd = 0; fd <= max_fd; fd++)
	{
		if (FD_ISSET(fd, &wfds) && fd != othor)
			send(fd, str, strlen(str), 0);
	}
}

void	register_client(int fd)
{
	max_fd = fd > max_fd ? fd : max_fd; //更新最大fd
	ids[fd] = count++; //分配客户端id
	msgs[fd] = NULL; //初始化消息缓存区
	FD_SET(fd, &afds); //加入监听集合
	sprintf(buf_write, "server: client %d just arrived\n", ids[fd]);
	notify_other(fd, buf_write); //广播给其ta人
}

void	remove_client(int fd)
{
	sprintf(buf_write, "server: client %d just left\n", ids[fd]);
	notify_other(fd, buf_write); //先广播，再关闭
	free(msgs[fd]); //释放消息缓冲区
	FD_CLR(fd, &afds); //从监听集合移除
	close(fd);
}

void	send_msg(int fd)
{
	char *msg;

		//注意⚠️ 第二个msg没有s
	while (extract_message(&(msgs[fd]), &msg)) //循环提取完整消息
	{
		sprintf(buf_write, "client %d: ", ids[fd]);
		notify_other(fd, buf_write); //先发前缀
		notify_other(fd, msg); //再发消息内容
		free(msg);
	}
}

int		create_socket()
{
	//注意⚠️
	max_fd = socket(AF_INET, SOCK_STREAM, 0); //创建TCP socket，AF_INET = IPv4，SOCK_STREAM = TCP
	if (max_fd < 0)
		fatal_error();
	FD_SET(max_fd, &afds); //把监听socket也加入fd集合
	return max_fd;
}

int		main(int ac, char **av)
{
	if (ac != 2)
	{
		write(2, "Wrong number of arguments\n", 26);
		exit(1);
	}

	FD_ZERO(&afds); //清空fd集合
		//注意⚠️ int
	int sockfd = create_socket();

	// START COPY-PASTE FROM MAIN
	struct sockaddr_in servaddr;
	bzero(&servaddr, sizeof(servaddr));

	servaddr.sin_family = AF_INET;
	servaddr.sin_addr.s_addr = htonl(2130706433); //127.0.0.1
		//注意⚠️ atoi
	servaddr.sin_port = htons(atoi(av[1])); // replace 8080 端口从命令行参数读

	if (bind(sockfd, (const struct sockaddr *)&servaddr, sizeof(servaddr))) //绑定地址和端口
		fatal_error();
			//注意⚠️ SOMAXCONN
	if (listen(sockfd, SOMAXCONN)) // 开始监听 the main uses 10, SOMAXCONN is 180 on my machine
		fatal_error();

	// END COPY-PASTE

	while (1)
	{
		// 重置
		rfds = wfds = afds;

		// 阻塞等事件
		if (select(max_fd + 1, &rfds, &wfds, NULL, NULL) < 0)
			fatal_error();

		//遍历所有fd
		for (int fd = 0; fd <= max_fd; fd++)
		{
				//注意⚠️ FT_ISSET
			if (!FD_ISSET(fd, &rfds)) //这个fd没有读事件，跳过
				continue;

			// 主监听socket有事件 = 新连接
			if (fd == sockfd)
			{
				socklen_t addr_len = sizeof(servaddr);
					//注意⚠️ struct
				int client_fd = accept(sockfd, (struct sockaddr *)&servaddr, &addr_len);
				if (client_fd >= 0)
				{
					//记录id
					register_client(client_fd);
					break ;
				}
			}
			//普通客户端有数据
			else
			{
				int read_bytes = recv(fd, buf_read, 1000, 0);
				if (read_bytes <= 0) // 0 = 断开连接, < 0 = 错误
				{
					remove_client(fd);
					break ;
				}
				// 可能是不完整消息，尝试提取完整行并转发
				buf_read[read_bytes] = '\0';
					//注意⚠️
				msgs[fd] = str_join(msgs[fd], buf_read); //拼接到缓冲区
				send_msg(fd); //尝试提取并转发
			}
		}
	}
	return 0;
}


//./mini_serv 4242

// # 终端1
// nc 127.0.0.1 4242

// # 终端2
// nc 127.0.0.1 4242

// # 终端3
// nc 127.0.0.1 4242

const WebSocket = require("ws");
const net = require("net");

const C_SERVER_HOST = "127.0.0.1";
const C_SERVER_PORT = 8080;

const wss = new WebSocket.Server({ port: 3000 });
console.log("WebSocket bridge running on ws://localhost:3000");

const clients = {};

function broadcastOnlineUsers() {
    const onlineUsers = Object.keys(clients).filter(u => !clients[u].isAdmin);
    const onlineStr = "\\onlineusers " + onlineUsers.join(",");
    Object.values(clients).forEach(client => {
        if (client.isAdmin) client.ws.send(onlineStr);
    });
}

wss.on("connection", (ws) => {
    console.log("Web client connected");

    ws.isAlive = true;
    ws.on("pong", () => (ws.isAlive = true));

    const cSocket = new net.Socket();
    let username = null;
    let isAdmin = false;

    cSocket.connect(C_SERVER_PORT, C_SERVER_HOST, () => {
        console.log("Connected to C server");
    });

    cSocket.on("data", (data) => {
        const messages = data.toString().split("\n").map(m => m.trim()).filter(m => m !== "");

        messages.forEach(msg => {
            if (msg.startsWith("ACCESS_GRANTED")) {
                console.log("Access granted from C server");
                ws.send(JSON.stringify({ type: "access_status", status: "granted" }));
                return;
            }

            if (msg.startsWith("WAIT_READER") || msg.startsWith("WAIT_WRITER")) {
                console.log("Access wait signal from C server");
                ws.send(JSON.stringify({ type: "access_status", status: "wait" }));
                return;
            }

            if (msg.startsWith("OFFLINE_MSG")) {
                ws.send(JSON.stringify({ type: "offline_message", message: msg.replace("OFFLINE_MSG", "").trim() }));
                return;
            }
            if (msg === "__OFFLINE_END__") {
                ws.send(JSON.stringify({ type: "offline_end" }));
                return;
            }
            if (msg === "__ADMIN__") {
                isAdmin = true;
                ws.send(JSON.stringify({ type: "is_admin", isAdmin: true }));
                return;
            }
            if (msg.startsWith("\\onlineusers") && isAdmin) {
                const users = msg.replace("\\onlineusers", "").trim().split(",").filter(u => u);
                ws.send(JSON.stringify({ type: "online_users", users }));
                return;
            }
            if (msg.startsWith("\\blockedusers") && isAdmin) {
                const users = msg.replace("\\blockedusers", "").trim().split(",").filter(u => u);
                ws.send(JSON.stringify({ type: "blocked_users", users }));
                return;
            }
            if (msg.startsWith("[SERVER]") && isAdmin) {
                ws.send(JSON.stringify({ type: "message", message: msg }));
                return;
            }

            if (msg.includes("Logged In") || msg.includes("Signed Up") || msg.includes("Auth Failed") || msg.includes("BLOCKED")) {
                const success = msg.includes("Logged In") || msg.includes("Signed Up");
                ws.send(JSON.stringify({ type: "auth", message: msg, success }));

                if (success) {
                    const match = msg.match(/User (\w+) (?:is|are)/);
                    if (match) {
                        username = match[1];
                        clients[username] = { ws, isAdmin };
                        broadcastOnlineUsers();
                    }
                }
                return;
            }

            ws.send(JSON.stringify({ type: "message", message: msg }));
        });
    });

    ws.on("message", (msg) => {
        const data = JSON.parse(msg);
        console.log("[DEBUG] Received from web client:", data); 

        switch (data.type) {
            case "signup":
                cSocket.write("1\n" + data.username + "\n" + data.password + "\n" + data.role + "\n");
                break;

            case "login":
                cSocket.write("2\n" + data.username + "\n" + data.password + "\n" + data.role + "\n");
                break;

            case "message":
                cSocket.write(data.recipient + "\n" + data.message + "\n");
                break;

            case "block":
                cSocket.write("/block " + data.username + "\n");
                break;

            case "unblock":
                cSocket.write("/unblock " + data.username + "\n");
                break;

            case "logout":
                console.log(`[DEBUG] Logout requested by ${username || "unknown user"}`);
                if (username && !cSocket.destroyed) {
                    cSocket.write("\\logout\n");
                }
                setTimeout(() => {
                    if (username) {
                        delete clients[username];
                        broadcastOnlineUsers();
                    }
                    ws.close();
                    cSocket.destroy();
                }, 100);
                break;
        }
    });

    ws.on("close", () => {
        if (username) {
            console.log(`[DEBUG] ${username} disconnected`);
            delete clients[username];
            broadcastOnlineUsers();
            if (!cSocket.destroyed) {
                cSocket.write(`DISCONNECT ${username}\n`);
                cSocket.destroy();
            }
        } else {
            cSocket.destroy();
        }
    });

    cSocket.on("close", () => {
        if (ws.readyState === WebSocket.OPEN) ws.close();
    });
});

setInterval(() => {
    wss.clients.forEach(ws => {
        if (!ws.isAlive) {
            console.log(`[DEBUG] Terminating dead client`);
            return ws.terminate();
        }
        ws.isAlive = false;
        ws.ping();
    });
}, 30000);

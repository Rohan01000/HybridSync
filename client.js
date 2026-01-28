const ws = new WebSocket("ws://localhost:3000");

const authContainer = document.getElementById("authContainer");
const chatContainer = document.getElementById("chatContainer");
const adminContainer = document.getElementById("adminContainer");
const authMsg = document.getElementById("authMsg");
const chatArea = document.getElementById("chatArea");
const adminChatArea = document.getElementById("adminChatArea");
const authForm = document.getElementById("authForm");
const sendBtn = document.getElementById("sendBtn");
const recipientInput = document.getElementById("recipient");
const messageInput = document.getElementById("message");
const onlineUsersList = document.getElementById("onlineUsersList");
const blockedUsersList = document.getElementById("blockedUsersList");
const readerContainer = document.getElementById("readerContainer");
const texts = document.querySelector('.texts');
const logoutBtn = document.getElementById("logoutBtn");
const waitingContainer = document.getElementById("waitingContainer");
const waitingText = document.getElementById("waitingText");
const circles = document.querySelectorAll(".box");
const body = document.body;
const downloadChatBtn = document.getElementById("downloadChatBtn");

const messages = [];

function renderMessages() {
    chatArea.textContent = messages.join("\n");
}

function renderAdminMessages(msg) {
    adminChatArea.textContent += msg + "\n";
    adminChatArea.scrollTop = adminChatArea.scrollHeight;
}

function renderOnlineUsers(users) {
    const uniqueUsers = [...new Set(users)];
    onlineUsersList.innerHTML = "";
    uniqueUsers.forEach(user => {
        const li = document.createElement("li");
        li.textContent = user;
        li.style.cursor = "pointer";
        li.addEventListener("click", () => {
            const action = confirm(`Block "${user}"? Cancel = Unblock.`) ? "block" : "unblock";
            ws.send(JSON.stringify({ type: action, username: user }));
        });
        onlineUsersList.appendChild(li);
    });
}

function renderBlockedUsers(users) {
    const uniqueblockedUsers = [...new Set(users)];
    blockedUsersList.innerHTML = "";
    uniqueblockedUsers.forEach(user => {
        const li = document.createElement("li");
        li.textContent = user;
        li.style.cursor = "pointer";
        blockedUsersList.appendChild(li);
    });
}

downloadChatBtn.addEventListener("click", () => {
    const chatHistory = texts.innerText;

    if (!chatHistory) {
        alert("Chat history is empty.");
        return;
    }

    const blob = new Blob([chatHistory], { type: "text/plain" });

    const link = document.createElement("a");
    link.href = URL.createObjectURL(blob);
    link.download = "chat-history.txt"; 

    document.body.appendChild(link);
    link.click();
    document.body.removeChild(link);
    URL.revokeObjectURL(link.href);
});

logoutBtn.addEventListener("click", () => {
    if (ws && ws.readyState === WebSocket.OPEN) {
        ws.send(JSON.stringify({ type: "logout" }));
        setTimeout(() => ws.close(), 200);
    }

    chatContainer.style.display = "none";
    adminContainer.style.display = "none";
    readerContainer.style.display = "none";
    waitingContainer.style.display = "none";
    circles.forEach(c => (c.style.display = "block"));

    authContainer.style.display = "flex";
    // authContainer.style.flexDirection = "column";
    // authContainer.style.justifyContent = "center";
    // authContainer.style.alignItems = "center";
    authMsg.textContent = "You have been logged out.";

    document.getElementById("username").value = "";
    document.getElementById("password").value = "";
    document.getElementById("role").value = "reader";
    document.getElementById("action").value = "login";

    chatArea.textContent = "";
    adminChatArea.textContent = "";
    if (texts) texts.textContent = "";

    document.body.classList.remove("reader-active", "writer-active");
    document.body.style = "";

    onlineUsersList.innerHTML = "";
    blockedUsersList.innerHTML = "";
});

ws.onmessage = (event) => {
    let data;
    try {
        data = JSON.parse(event.data);
    } catch (e) {
        console.error("Invalid JSON", event.data);
        return;
    }

    switch (data.type) {
        case "auth":
            authMsg.innerText = data.message;
            if (data.success) {
                currentRole = document.getElementById("role").value.toLowerCase();
                authContainer.style.display = "none";
                waitingContainer.style.display = "flex";
                waitingText.textContent = "Logging in... checking access...";
            }
            break;

        case "access_status":
            if (data.status == "wait") {
                document.body.style.backgroundColor = "#181818";
                waitingText.textContent = "Please wait... another user is active. Retrying...";
            } else if (data.status === "granted") {
                waitingContainer.style.display = "none";
                if (currentRole === "reader") {
                    circles.forEach(c => c.style.display = "none");
                    readerContainer.style.display = "block";
                    chatContainer.style.display = "none";
                    document.body.classList.add("reader-active");
                    sendBtn.disabled = true;
                    messageInput.disabled = true;
                    recipientInput.disabled = true;
                } else if (currentRole === "writer") {
                    circles.forEach(c => c.style.display = "none");
                    chatContainer.style.display = "block";
                    readerContainer.style.display = "none";
                    document.body.classList.add("writer-active");
                    sendBtn.disabled = false;
                    messageInput.disabled = false;
                    recipientInput.disabled = false;
                }
            }
            break;

        case "offline_message":
            if (texts) {
                const p = document.createElement("p");
                p.textContent = data.message;
                texts.appendChild(p);
                texts.scrollTop = texts.scrollHeight;
            }
            break;

        case "offline_end":
            if (texts) {
                const hr = document.createElement("hr");
                hr.style.border = "1px solid #444";
                texts.appendChild(hr);
            }
            break;

        case "is_admin":
            if (data.isAdmin) {
                circles.forEach(c => c.style.display = "none");
                authContainer.style.display = "none";
                chatContainer.style.display = "none";
                readerContainer.style.display = "none";
                waitingContainer.style.display = "none";
                adminContainer.style.display = "grid";
            }
            break;

        case "online_users":
            renderOnlineUsers(data.users);
            break;

        case "message":
            messages.push(data.message);
            renderMessages();
            if (adminContainer.style.display === "grid") {
                renderAdminMessages(data.message);
            }
            break;

        case "blocked_users":
            renderBlockedUsers(data.users);
            break;

        default:
            console.warn("Unknown message type:", data);
    }
};

ws.onopen = () => console.log("Connected to server bridge");
ws.onclose = () => console.log("Disconnected from server");
ws.onerror = (err) => console.error("WebSocket error:", err);

authForm.addEventListener("submit", (e) => {
    e.preventDefault();
    const type = document.getElementById("action").value;
    const username = document.getElementById("username").value;
    const password = document.getElementById("password").value;
    const role = document.getElementById("role").value;
    ws.send(JSON.stringify({ type, username, password, role }));
});

function sendMessage() {
    const recipient = recipientInput.value.trim();
    const message = messageInput.value.trim();
    if (!recipient || !message) return;
    ws.send(JSON.stringify({ type: "message", recipient, message }));
    messageInput.value = "";
    messageInput.focus();
}

sendBtn.addEventListener("click", sendMessage);
messageInput.addEventListener("keypress", (e) => {
    if (e.key === "Enter") {
        sendMessage();
        e.preventDefault();
    }
});

document.getElementById("blockBtn").addEventListener("click", () => {
    const userToBlock = recipientInput.value.trim();
    if (!userToBlock) return;
    ws.send(JSON.stringify({ type: "block", username: userToBlock }));
    alert(`User "${userToBlock}" blocked`);
    recipientInput.value = "";
});

document.getElementById("unblockBtn").addEventListener("click", () => {
    const userToUnblock = recipientInput.value.trim();
    if (!userToUnblock) return;
    ws.send(JSON.stringify({ type: "unblock", username: userToUnblock }));
    alert(`User "${userToUnblock}" unblocked`);
    recipientInput.value = "";
});

window.addEventListener("beforeunload", () => {
    if (ws && ws.readyState === WebSocket.OPEN) {
        ws.send(JSON.stringify({ type: "logout" }));
        ws.close();
    }
});

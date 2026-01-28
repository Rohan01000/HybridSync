const ws = new WebSocket('ws://localhost:3000');

ws.onopen = () => {
    console.log('Connected to bridge server');
};

ws.onmessage = (event) => {
    const chatBox = document.getElementById('chat-box');
    chatBox.value += event.data + '\n';
    chatBox.scrollTop = chatBox.scrollHeight; // Auto scroll
};

ws.onclose = () => {
    console.log('Disconnected from bridge server');
};

ws.onerror = (err) => {
    console.error('WebSocket error:', err);
};

// Send message function
function sendMessage() {
    const input = document.getElementById('msg-input');
    const recipient = document.getElementById('recipient');
    if (input.value.trim() === '' || recipient.value.trim() === '') return;

    ws.send(recipient.value + '\n' + input.value); // Match C server expected format
    input.value = '';
}

// Attach send button
document.getElementById('send-btn').addEventListener('click', sendMessage);

// Optional: Send on Enter key
document.getElementById('msg-input').addEventListener('keypress', (e) => {
    if (e.key === 'Enter') {
        sendMessage();
        e.preventDefault();
    }
});

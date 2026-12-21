const reply = document.getElementById('reply');

document.getElementById('form').addEventListener('submit', async (event) => {
  event.preventDefault();
  const name = document.getElementById('name').value;
  try {
    reply.textContent = await window.__long.invoke('greet', { name });
  } catch (error) {
    reply.textContent = error.message;
  }
});

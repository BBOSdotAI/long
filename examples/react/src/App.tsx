import { type FormEvent, useState } from 'react';
import { invoke, LongError } from '@long-apps/api';

export function App() {
  const [name, setName] = useState('');
  const [reply, setReply] = useState('');

  async function greet(event: FormEvent) {
    event.preventDefault();
    try {
      setReply(await invoke<string>('greet', { name }));
    } catch (error) {
      setReply(error instanceof LongError ? error.message : String(error));
    }
  }

  return (
    <main>
      <h1>Greet</h1>
      <form onSubmit={greet}>
        <label htmlFor="name">Name</label>
        <input id="name" value={name} onChange={(event) => setName(event.target.value)} autoComplete="off" />
        <button type="submit">Greet</button>
      </form>
      <p id="reply" role="status">{reply}</p>
    </main>
  );
}

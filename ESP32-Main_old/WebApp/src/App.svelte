<!-- src/App.svelte -->
<script lang="ts">
  import { onMount } from 'svelte'
  import LoginPage from './lib/LoginPage.svelte'
  import { WebSocketStore } from './stores/WebSocketStore'
  import APIPreview from './lib/APIPreview.svelte'
  import Header from './lib/Header.svelte'

  let login = $state(true)
  onMount(() => {
    // WebSocketStore.connect()
    return () => {
      // WebSocketStore.disconnect()
    }
  })
</script>

<div class="app flex flex-col h-screen">
  <!-- Меню с именем устройства -->
  <Header />

  <!-- Основной контент -->
  <main class="flex-1 p-2 flex flex-col">
    {#if !login}
      <LoginPage onLogin={() => (login = true)} />
    {:else}
      <APIPreview />
    {/if}
  </main>

  <footer></footer>
</div>

<style>
  /* Стили для светлой темы */
  :global(body.light) {
    color: #252525; /* Цвет текста для светлой темы */
    background: radial-gradient(circle, rgba(255, 221, 192, 1) 0%, rgba(215, 204, 208, 1) 67%, rgba(130, 205, 224, 1) 100%);
  }

  /* Стили для темной темы */
  :global(body.dark) {
    color: #e2e3e7; /* Цвет текста для темной темы */
    background: radial-gradient(circle, rgba(43, 88, 118, 1) 0%, rgba(53, 56, 110, 1) 71%, rgba(78, 67, 118, 1) 100%);
  }
</style>

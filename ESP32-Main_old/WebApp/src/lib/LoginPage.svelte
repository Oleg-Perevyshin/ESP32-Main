<script lang="ts">
  import { t } from './locales/i18n'
  import * as UI from 'poe-svelte-ui-lib'

  interface Props {
    login?: boolean
    onLogin?: () => void
  }

  let { login = false, onLogin }: Props = $props()

  let username: string = $state('')
  let password: string = $state('')
  let infoMessage: string = $state('')

  const handleSubmit = async () => {
    const response = await fetch('/login', {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: JSON.stringify({ userName: username, userPass: password }),
    })

    if (response.ok) {
      login = true
      if (onLogin) onLogin()
    } else {
      const errorMessage = await response.text()
      infoMessage = errorMessage || $t('login.error')
      login = false
    }
  }
</script>

<div class="flex h-full justify-center items-center">
  <div class="w-1/2 border border-(--border-color) bg-(--field-color) rounded-2xl p-4 flex items-center flex-col gap-2">
    <h3>{$t('login.entry')}</h3>
    <UI.Input label={{ name: $t('login.login') }} bind:value={username} type="text" />
    <UI.Input label={{ name: $t('login.password') }} bind:value={password} type="password" />
    <UI.Button content={{ name: $t('login.signIn') }} componentClass="w-40" onClick={handleSubmit} />

    <div class="text-red-500">{infoMessage}</div>
  </div>
</div>

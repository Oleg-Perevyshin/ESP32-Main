<script lang="ts">
  import { DeviceStore } from '../stores/DeviceStore'
  import { WebSocketStore } from '../stores/WebSocketStore'
  import { t } from './locales/i18n'
  import * as UI from 'poe-svelte-ui-lib'
  import { appURL, decompressFromGzip } from './Utils/Common'
  import type { IDevice } from '../stores/Interfaces'
  import yaml from 'js-yaml'

  interface Props {
    login?: boolean
    onLogin?: () => void
  }

  let { login = false, onLogin }: Props = $props()

  let username: string = $state('admin')
  let password: string = $state('')
  let infoMessage: string = $state('')

  const handleSubmit = async () => {
    const params = new URLSearchParams()
    params.append('userName', 'admin')
    params.append('userPass', '')

    const response = await fetch(`${appURL}/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: params,
    })

    if (response.ok) {
      const arrayBuffer = await response.arrayBuffer()
      const uint8Array = new Uint8Array(arrayBuffer)
      const yamlText = await decompressFromGzip(uint8Array)

      const parsedData = yaml.load(yamlText)

      let parsedAPI: UI.UIComponent[] = []

      if (parsedData && typeof parsedData === 'object' && 'components' in parsedData) {
        parsedAPI = parsedData.components as UI.UIComponent[]
      }

      const devsn = response.headers.get('DevSN')
      if (devsn) {
        DeviceStore.set({
          apiData: {
            ...($DeviceStore.apiData as IDevice),
            DevSN: devsn ?? '',
            Modules: [{ ModSN: devsn, ModFW: 0, ModBusID: 0, ModIface: 0, ModBindKey: '', ModName: 'PAS-Device', UIBlocks: parsedAPI }],
          },
          dynamicValues: {},
        })
        login = true
        WebSocketStore.connect()
        if (onLogin) onLogin()
      }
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
    <UI.Button content={{ name: $t('login.signIn') }} componentClass="w-40" onClick={handleSubmit} keyBind={{ key: 'Enter' }} />

    <div class="text-red-500">{infoMessage}</div>
  </div>
</div>

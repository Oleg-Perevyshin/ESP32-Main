<script lang="ts">
  import { onMount } from 'svelte'
  import * as UI from 'poe-svelte-ui-lib'
  import IconLightDark from '../appIcons/IconLightDark.svelte'
  import { Language, LOCALES } from './locales/i18n'
  import { fade } from 'svelte/transition'
  import { DeviceStore } from '../stores/DeviceStore'
  import type { IDevice } from '../stores/Interfaces'

  let currentTheme: boolean = $state(true)
  let showLanguageModal = $state(false)
  let currentLanguage = $state(LOCALES[0])
  let currentDevice: IDevice | null = $state(null)

  onMount(() => {
    if (typeof window !== 'undefined') {
      const savedLanguage = localStorage.getItem('AppLanguage')
      if (savedLanguage) {
        const lang = LOCALES.find((lang) => lang.value === savedLanguage)
        if (lang) {
          currentLanguage = lang
          Language.set(lang.value)
          UI.Language.set(lang.value)
        }
      } else {
        localStorage.setItem('AppLanguage', 'ru')
      }

      const savedTheme = localStorage.getItem('AppTheme') || 'light'
      document.body.classList.toggle('dark', savedTheme === 'dark')
      document.body.classList.toggle('light', savedTheme === 'light')
      currentTheme = savedTheme === 'light'

      if (localStorage.getItem('IsOnline') === null) {
        localStorage.setItem('IsOnline', 'false')
      }
      document.addEventListener('click', handleClickOutside)
    }

    const unsubscribe = DeviceStore.subscribe((value) => (currentDevice = value.apiData))

    return () => {
      unsubscribe()

      document.removeEventListener('click', handleClickOutside)
    }
  })

  const handleClickOutside = (event: MouseEvent) => {
    const target = event.target as HTMLElement
    const isClickOutsideLang = !target.closest('.lang-button')
    if (isClickOutsideLang && showLanguageModal) showLanguageModal = false
  }

  const switchTheme = () => {
    currentTheme = !currentTheme
    document.body.classList.toggle('dark', !currentTheme)
    document.body.classList.toggle('light', currentTheme)
    localStorage.setItem('AppTheme', currentTheme ? 'light' : 'dark')
  }

  const switchLanguage = (value: string) => {
    const lang = LOCALES.find((lang) => lang.value === value)
    if (lang) {
      Language.set(lang.value)
      UI.Language.set(lang.value)
      currentLanguage = lang
      localStorage.setItem('AppLanguage', lang.value)
      showLanguageModal = false
    }
  }
</script>

<!-- Разметка компонента -->
<header class="m-2 flex min-h-14 items-center justify-between rounded-full bg-(--back-color)/70 px-4">
  <!-- Имя устройства -->
  <div class="flex items-end gap-4">
    <h3 class="leading-8">{currentDevice?.Modules[0].ModName}</h3>
    <p class="text-sm text-gray-500 leading-7">{currentDevice?.DevSN}</p>
  </div>

  <div class="flex w-fit gap-2">
    <div class="relative mx-1 flex h-full items-center">
      <UI.Button
        wrapperClass="lang-button w-7"
        content={{ icon: currentLanguage.component }}
        onClick={() => (showLanguageModal = !showLanguageModal)}
      />
      {#if showLanguageModal}
        <div
          class="absolute top-full left-0 z-50 w-44 -translate-x-1/2 transform rounded-2xl bg-(--container-color) px-2 shadow-lg"
          transition:fade={{ duration: 250 }}
        >
          {#each LOCALES as lang (lang.value)}
            <UI.Button
              content={{ name: lang.name, icon: lang.component }}
              componentClass="h-12 border-0 bg-transparent shadow-none pl-13 text-left hover:translate-x-1 hover:shadow-none"
              onClick={() => switchLanguage(lang.value)}
            />
          {/each}
        </div>
      {/if}
    </div>
    <UI.Button content={{ icon: IconLightDark }} wrapperClass="w-8 mx-1" onClick={switchTheme} />
  </div>
</header>

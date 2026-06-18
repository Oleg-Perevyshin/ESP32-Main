import globals from 'globals'
import pluginJs from '@eslint/js'
import tseslint from 'typescript-eslint'

/**
 * @typedef {Object} ESLintConfig
 * @property {string[]} files - The files to lint.
 * @property {Object} languageOptions - Language options for the linter.
 * @property {Object} [globals] - Global variables.
 * @property {Object} [configs] - Configurations for ESLint.
 */

/** @type {ESLintConfig[]} */
export default [
  { files: ['**/*.{js,mjs,cjs,ts}'] },
  { languageOptions: { globals: globals.browser } },
  pluginJs.configs.recommended,
  ...tseslint.configs.recommended,
]
